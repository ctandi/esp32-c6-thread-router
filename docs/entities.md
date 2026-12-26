# Values the router reports

<!-- Generated from shared/entities.yaml by tools/generate_entities.py. Do not edit. -->

The web interface, the local API, MQTT and the Home Assistant integration all show these values.
Percentages are measured over the last five minutes.

| Name | Key | Unit | Meaning |
|---|---|---|---|
| Health | `health` |  | Good, Fair or Poor |
| Health reason | `health_reason` |  | One sentence explaining the health rating |
| Lost Thread messages | `lost_messages` | % | Messages given up after all repeats, last 5 minutes |
| Interrupted by own Wi-Fi | `interrupted_by_wifi` | % | Thread transmissions cut off because the router's own Wi-Fi needed the radio |
| Thread channel busy | `channel_busy` | % | Transmissions where the channel was taken by others |
| Repeated transmissions | `retries` | % | Repeats per message |
| Damaged packets received | `damaged_frames` | % | Received packets with errors |
| Thread role | `thread_role` |  | leader, router, child, detached or disabled |
| Thread channel | `thread_channel` |  | 11 to 26 |
| Thread network name | `thread_network_name` |  | Name of the Thread network |
| Thread devices | `thread_devices` |  | Devices that registered a name with the router |
| Direct Thread neighbours | `thread_neighbors` |  | Devices this router talks to directly |
| Thread child devices | `thread_children` |  | Mostly battery devices attached to this router |
| Thread routers | `thread_routers` |  | Routers in the network, including this one |
| Other border routers | `other_border_routers` |  | Other border routers seen on the home network |
| Thread packets received | `thread_rx_packets` |  | Since start |
| Thread packets sent | `thread_tx_packets` |  | Since start |
| Packets into Thread | `routed_in_packets` |  | Forwarded from the home network |
| Packets out of Thread | `routed_out_packets` |  | Forwarded to the home network |
| Wi-Fi signal | `wifi_signal` | dBm | Closer to zero is better |
| Wi-Fi channel | `wifi_channel` |  | 1 to 14 |
| Wi-Fi reconnects | `wifi_reconnects` |  | Since start |
| Running time | `uptime` | s | Seconds since start |
| Free memory | `free_memory` | B | Free memory now |
| Lowest free memory | `lowest_free_memory` | B | Least free memory since start |
| Chip temperature | `temperature` | °C | Inside the chip, not the room |
| Last restart reason | `restart_reason` |  | Why the router started |
| Radio mode | `radio_mode` |  | Balanced, Prefer Thread or Automatic |
| Radio priority now | `radio_priority` |  | What is in use at the moment |
