# Values the router reports

<!-- Generated from shared/entities.yaml by tools/generate_entities.py. Do not edit. -->

The web interface, the local API, MQTT and the Home Assistant integration all show these values.
Percentages are measured over the last five minutes.

**Mode:** where the value exists. Wi-Fi is the standalone router; USB is the board as a radio with
Home Assistant's OpenThread Border Router app, where only the integration shows values.

| Name | Key | Unit | Mode | Meaning |
|---|---|---|---|---|
| Health | `health` |  | Wi-Fi and USB | Good, Fair or Poor |
| Health reason | `health_reason` |  | Wi-Fi and USB | One sentence explaining the health rating |
| Lost Thread messages | `lost_messages` | % | Wi-Fi | Messages given up after all repeats, last 5 minutes |
| Interrupted by own Wi-Fi | `interrupted_by_wifi` | % | Wi-Fi | Thread transmissions cut off because the router's own Wi-Fi needed the radio |
| Thread channel busy | `channel_busy` | % | Wi-Fi and USB | Transmissions where the channel was taken by others |
| Repeated transmissions | `retries` | % | Wi-Fi | Repeats per message |
| Damaged packets received | `damaged_frames` | % | Wi-Fi and USB | Received packets with errors |
| Thread role | `thread_role` |  | Wi-Fi and USB | leader, router, child, detached or disabled |
| Thread channel | `thread_channel` |  | Wi-Fi | 11 to 26 |
| Thread network name | `thread_network_name` |  | Wi-Fi and USB | Name of the Thread network |
| Thread devices | `thread_devices` |  | Wi-Fi | Devices that registered a name with the router |
| Direct Thread neighbours | `thread_neighbors` |  | Wi-Fi and USB | Devices this router talks to directly |
| Thread child devices | `thread_children` |  | Wi-Fi and USB | Mostly battery devices attached to this router |
| Thread routers | `thread_routers` |  | Wi-Fi and USB | Routers in the network, including this one |
| Other border routers | `other_border_routers` |  | Wi-Fi | Other border routers seen on the home network |
| Thread packets received | `thread_rx_packets` |  | Wi-Fi | Since start |
| Thread packets sent | `thread_tx_packets` |  | Wi-Fi | Since start |
| Packets into Thread | `routed_in_packets` |  | Wi-Fi and USB | Forwarded from the home network |
| Packets out of Thread | `routed_out_packets` |  | Wi-Fi and USB | Forwarded to the home network |
| Wi-Fi signal | `wifi_signal` | dBm | Wi-Fi | Closer to zero is better |
| Wi-Fi channel | `wifi_channel` |  | Wi-Fi | 1 to 14 |
| Wi-Fi reconnects | `wifi_reconnects` |  | Wi-Fi | Since start |
| Running time | `uptime` | s | Wi-Fi | Seconds since start |
| Free memory | `free_memory` | B | Wi-Fi | Free memory now |
| Lowest free memory | `lowest_free_memory` | B | Wi-Fi | Least free memory since start |
| Chip temperature | `temperature` | °C | Wi-Fi | Inside the chip, not the room |
| Last restart reason | `restart_reason` |  | Wi-Fi | Why the router started |
| Radio mode | `radio_mode` |  | Wi-Fi | Balanced, Prefer Thread or Automatic |
| Radio priority now | `radio_priority` |  | Wi-Fi | What is in use at the moment |
| Failed Thread messages | `failed_messages` | % | USB | Average message error rate of the directly connected devices, as the app reports it |
| Devices in the Thread network | `network_devices` |  | USB | Routers and their children, without the border router |
| Thread frames received | `radio_rx_frames` |  | USB | Radio frames since the app started |
| Thread frames sent | `radio_tx_frames` |  | USB | Radio frames since the app started |
