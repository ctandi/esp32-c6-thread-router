#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Runs inside the test container: the border router and a few simulated Thread devices.

Device 1 is the border router's radio. 2 is another router, 3 a powered end device and
4 a sleeping one. A small HTTP server lets the tests control them:
    GET  /ready         200 once everything has joined
    POST /cli/<n>       runs one command on device n (1 = the border router), returns its output
    POST /stop/<n>, /start/<n>, /agent/stop, /agent/start
The network is new on every start and exists only in this container.
"""

import http.server
import os
import queue
import subprocess
import threading
import time

AGENT = "/opt/otbr-stable/sbin/otbr-agent"
CTL = "/opt/otbr-stable/sbin/ot-ctl"
RADIO = "spinel+hdlc+forkpty:///usr/local/bin/ot-sim-rcp?forkpty-arg=1"
# Which program each simulated device runs, and its commands before joining.
DEVICES = {
    2: ("ot-cli-ftd", ["routerselectionjitter 1", "mode rdn"]),
    3: ("ot-cli-ftd", ["routereligible disable", "mode rn"]),
    4: ("ot-cli-mtd", ["mode -", "pollperiod 3000"]),
}

nodes = {}
agent = None
ready = threading.Event()
lock = threading.Lock()


class Node:
    def __init__(self, number, program):
        self.process = subprocess.Popen([program, str(number)], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                        cwd="/tmp", bufsize=1)
        self.lines = queue.Queue()
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.process.stdout:
            self.lines.put(line.rstrip("\r\n"))

    def run(self, command, timeout=10):
        while not self.lines.empty():
            self.lines.get()
        self.process.stdin.write(command + "\n")
        self.process.stdin.flush()
        out = []
        end = time.time() + timeout
        while time.time() < end:
            try:
                line = self.lines.get(timeout=end - time.time())
            except (queue.Empty, ValueError):
                break
            line = line.removeprefix("> ")
            if line == command:
                continue
            if line == "Done" or line.startswith("Error "):
                out.append(line)
                return "\n".join(out)
            out.append(line)
        return "\n".join(out + ["Error timeout"])


def ctl(command, timeout=15):
    done = subprocess.run([CTL, "-I", "wpan0", *command.split()], capture_output=True, text=True, timeout=timeout)
    return (done.stdout + done.stderr).replace("\r", "")


def shell(command):
    subprocess.run(command, shell=True, check=False, capture_output=True)


def firewall():
    # What the app's start script sets up and otbr-agent expects to exist.
    for name in ("deny-src", "deny-src-swap", "allow-dst", "allow-dst-swap"):
        shell(f"ipset create -exist otbr-ingress-{name} hash:net family inet6")
    shell("ip6tables -N OTBR_FORWARD_INGRESS; ip6tables -N OTBR_FORWARD_EGRESS")


def start_agent():
    global agent
    agent = subprocess.Popen([AGENT, "-I", "wpan0", "-B", "eth0", "-d5", "--rest-listen-address", "0.0.0.0",
                              "--rest-listen-port", "8081", RADIO], stdout=open("/tmp/agent.log", "a"),
                             stderr=subprocess.STDOUT)
    end = time.time() + 30
    while time.time() < end:
        if "Done" in ctl("state", timeout=5):
            return
        time.sleep(0.5)
    raise RuntimeError("otbr-agent did not start, see /tmp/agent.log")


def stop_agent():
    agent.terminate()
    agent.wait(timeout=10)


def form_network():
    for command in ("dataset init new", "dataset channel 15", "dataset networkname ETR-Sim", "dataset commit active",
                    "ifconfig up", "thread start"):
        ctl(command)
    end = time.time() + 60
    while "leader" not in ctl("state"):
        if time.time() > end:
            raise RuntimeError("no leader")
        time.sleep(1)


def join(number):
    program, commands = DEVICES[number]
    node = nodes[number] = Node(number, program)
    node.run("factoryreset", timeout=2)
    time.sleep(0.5)
    dataset = ctl("dataset active -x").split("\n")[0].strip()
    for command in [f"dataset set active {dataset}", *commands, "ifconfig up", "thread start"]:
        answer = node.run(command)
        if answer.startswith("Error") or "\nError" in answer:
            # Never print the command: it can contain the test network's key.
            raise RuntimeError(f"device {number} refused a command: {answer.splitlines()[-1]}")


def joined(number, roles, timeout=150):
    end = time.time() + timeout
    while time.time() < end:
        answer = nodes[number].run("state")
        if answer.split("\n")[0] in roles:
            return
        time.sleep(2)
    raise RuntimeError(f"device {number} did not join")


def setup():
    firewall()
    start_agent()
    ctl("srp server enable")
    form_network()
    for number in DEVICES:
        join(number)
    joined(2, ("router",))
    joined(3, ("child",))
    joined(4, ("child",))
    # The devices register a name with the border router, as real ones do.
    for number, name in ((2, "sim-plug"), (3, "sim-lamp"), (4, "sim-button")):
        for command in (f"srp client host name {name}", "srp client host address auto",
                        f"srp client service add {name} _sim._udp 1234", "srp client autostart enable"):
            nodes[number].run(command)
    ready.set()
    print("ready", flush=True)


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def answer(self, status, text=""):
        body = text.encode()
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        self.answer(200 if ready.is_set() else 503)

    def do_POST(self):
        parts = self.path.strip("/").split("/")
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0)).decode()
        with lock:
            try:
                if parts[0] == "cli":
                    number = int(parts[1])
                    self.answer(200, ctl(body) if number == 1 else nodes[number].run(body))
                    return
                if parts == ["agent", "stop"]:
                    stop_agent()
                elif parts == ["agent", "start"]:
                    start_agent()
                elif parts[0] == "stop":
                    nodes.pop(int(parts[1])).process.kill()
                elif parts[0] == "start":
                    join(int(parts[1]))
                else:
                    self.answer(404)
                    return
                self.answer(200)
            except Exception as error:  # the test shows it
                self.answer(500, f"{type(error).__name__}: {error}")


if __name__ == "__main__":
    os.chdir("/tmp")
    server = http.server.ThreadingHTTPServer(("0.0.0.0", 9090), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    setup()
    while True:
        time.sleep(3600)
