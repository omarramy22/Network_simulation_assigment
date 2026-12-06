# Network Simulation Assignment (ns-3.42)

Everything here was built and run on ns-3.42, the release the course manual describes, inside Ubuntu 26.04 on WSL2 with g++ 15.2 and a Release build. Every output file mentioned below sits in `results/`, and `run_all.sh` regenerates the lot. The `./ns3` wrapper in 3.42 crashes on Python 3.14, so the build went through cmake and ninja directly. On an older Python, `./ns3 run "scratch/<name> <args>"` does the same job.

```
cmake -G Ninja .. -DCMAKE_BUILD_TYPE=release -DNS3_EXAMPLES=OFF -DNS3_TESTS=OFF
ninja scratch_lan-ping scratch_q2c scratch_part3_olsr scratch_q4_ospf_failure scratch_finalquestion
LD_LIBRARY_PATH=build/lib build/scratch/ns3.42-<name> <args>
```

| Question | Source | Runs (output dir) |
|---|---|---|
| Ping LAN | `scratch/lan-ping.cc` | `--payload=72`, `--payload=96` (`lan-ping-72`, `lan-ping-96`) |
| (a) static routing | `scratch/q2c.cc` | `--maxMiB=64`, `--maxMiB=48` (`q2c-64`, `q2c-48`) |
| (b) OLSR | `scratch/part3_olsr.cc` | default (fail at 20 s), `--fail1=24` (`olsr-baseline`, `olsr-fail24`) |
| (c) OSPF-like | `scratch/q4_ospf_failure.cc` | default (fast metric 2), `--fastMetric=8 --stop=160` (`ospf-metric2`, `ospf-metric8`) |
| (d) ARP/fragmentation | `scratch/finalquestion.cc` | `--size=3000`, `--size=600` (`fq-3000`, `fq-600`) |

## Source links

Repository: https://github.com/omarramy22/Network_simulation_assigment

| Question | GitHub |
|---|---|
| Ping LAN | https://github.com/omarramy22/Network_simulation_assigment/blob/main/scratch/lan-ping.cc |
| (a) static routing | https://github.com/omarramy22/Network_simulation_assigment/blob/main/scratch/q2c.cc |
| (b) OLSR | https://github.com/omarramy22/Network_simulation_assigment/blob/main/scratch/part3_olsr.cc |
| (c) OSPF-like | https://github.com/omarramy22/Network_simulation_assigment/blob/main/scratch/q4_ospf_failure.cc |
| (c) companion (Ideone) | https://github.com/omarramy22/Network_simulation_assigment/blob/main/scratch/q4_dijkstra_ideone.cc |
| (d) ARP/fragmentation | https://github.com/omarramy22/Network_simulation_assigment/blob/main/scratch/finalquestion.cc |

Question (c) also has the Ideone link the assignment asks for: https://ideone.com/4z20vQ. Ideone has no ns-3, so that page shows the source and a compile error on the ns3 headers. A second Ideone page, https://ideone.com/qrTv1D, runs a plain C++ companion (`scratch/q4_dijkstra_ideone.cc`) that repeats the routing decisions with Dijkstra: the R1 to R7 path and cost at the start, after R3-R5 fails and after it returns, for fast metric 2 and 8. It covers the routing logic only, not TCP throughput or delay. The program builds and runs under ns-3.42, and its output is in `results/ospf-metric2` and `results/ospf-metric8`.

## Screenshots

Terminal screenshots live in `screenshots/`: ping at 72 and 96 bytes with the Ping log lines, (a) at 64 and 48 MiB, (b) baseline and `--fail1=24`, (c) at metric 2 and 8, and (d) at 3000 and 600 bytes. Plain ping screenshots without log lines are in `results/lan-ping-72` and `results/lan-ping-96`.

## Ping LAN

The first ping takes 14.198 ms with a 72-byte payload and 14.208 ms with 96. Every later ping takes 0.08 ms and 0.089 ms. ARP explains the gap. In the 72-byte capture (`results/lan-ping-72/lan-ping-0-0.pcap`) n0 sends its ARP request at 1.006 s and gets an answer within microseconds, but the echo reply is held up as well, because n1 has to ARP for n0 before it can respond, and that exchange starts at 1.014 s. Once both caches are filled the RTT is serialization plus propagation and nothing else. A packet crosses two 80 Mbps links, so one direction costs 2 x (10 us to clock 100 bytes onto the wire + 8 us of delay) = 36 us, and the round trip lands near 72 us plus a little framing, which the simulator prints as 0.08 ms. Going to 96 bytes adds 24 x 8 / 80 Mbps = 2.4 us per crossing, so 9.6 us over four, and the RTT moves from 0.080 to 0.089 ms. The ARP delay stays put.

The Ping log component needs a build with logging (`-DNS3_LOG=ON`) because the Release build compiles it out. `console-with-log.txt` in each result folder comes from `ns3.42-lan-ping-default` and timestamps every request and reply. The first ping goes out at 1.000000 s and returns at 1.014198 s, and later replies arrive 80 us after their requests. `demo.sh lan-ping --payload=<n> --stop=11` reproduces the plain run.

## (a) Static routing (`q2c`)

Both transfers finish with zero loss. The 64 MiB file arrives in full (BytesReceived = 67108864) at 19.88 s and the 48 MiB file (50331648) at 15.24 s, each at about 29.7 Mbps because the 30 Mbps core links are the bottleneck. Counted from the 1.2 s start, the transfers take 18.7 s and 14.0 s, a 4 to 3 ratio that matches the file sizes.

The per-link counters in `console.txt` show the data crossing R1->R3, R3->R5 and R5->R6 (46349 packets on each in the 64 MiB run), while the ACKs cross R6->R4, R4->R2 and R2->R1 (23176 on each). The two directions differ because every router forwards on the destination address alone. Host B's subnet is reached through the R1-R3-R5-R6 chain and Host A's through R6-R4-R2-R1, exactly as the static route table says. IP never asks the return path to mirror the forward one. FlowMonitor reports 0% loss on both flows. Nothing was dropped.

The labelled topology is `q2c-topology.png` (editable source: `q2c-topology.drawio`):

![Question (a) topology](q2c-topology.png)

A text version:

```
LAN A 10.22.1.0/24 (CSMA 80 Mbps, 8 us)            LAN B 10.22.6.0/24 (CSMA 80 Mbps, 8 us)
HostA .2 - SwA - R1 .1                                  R6 .1 - SwB - HostB .2
  R1-R2 10.22.12.0/30   R1-R3 10.22.13.0/30   R2-R3 10.22.23.0/30   R2-R4 10.22.24.0/30
  R3-R5 10.22.35.0/30   R4-R5 10.22.45.0/30   R4-R6 10.22.46.0/30   R5-R6 10.22.56.0/30
  all core links PointToPoint 30 Mbps, 4 ms, .1 = lower-numbered router
forward:  A -> R1 -> R3 -> R5 -> R6 -> B        return: B -> R6 -> R4 -> R2 -> R1 -> A
```

## (b) OLSR (`part3_olsr`)

The five routers run OLSR and nothing installs routes by hand. Each LAN is announced to the mesh through an OLSR HNA entry, and the LAN-facing interfaces are excluded from OLSR itself. Hosts get static default routes to their local router. Hello, TC and HNA intervals are cut to 0.5, 1 and 1 s (defaults 2, 5 and 5) so the LAN routes appear sooner. Even so, the SYNs sent at 1.2 s and 4.2 s die while OLSR converges, and the handshake succeeds only at the 10.2 s retry. TCP keeps its default settings.

In the baseline run the transfer starts around 10.2 s and settles at about 19.3 Mbps, the core link rate. R2-R4 fails at 20 s. The 22 s progress sample shows 1448 bytes and the 24 s sample 860 KB, and from 26 s the 3-hop path R1-R3-R5-R4 carries full rate. OLSR has to miss a few Hello and TC rounds before it drops the dead link, and TCP's retransmission timer stretches the pause a little more. Restoring R2-R4 at 32 s causes no visible dip because the fallback already runs at link speed. R1-R2 fails at 50 s and stalls the sink for about 3 s (14 KB in the 52 s sample), traffic resumes through R3 and R5 by 54 to 56 s, and R1-R2 comes back at 62 s. The file finishes near 98 s with BytesReceived = 188743680 (180 MiB) and 166 packets lost to the failures, all retransmitted by TCP. R1's table in `olsr-routes.txt` points to R2 at 16, 40 and 74 s and to R3 at 28 and 58 s, the fallback the topology predicts.

Moving the first failure to 24 s changes little. The transfer has run four seconds longer when it hits, the 26 s sample reads zero, recovery looks the same, and the run ends at the same time with 167 lost packets against 166.

## (c) OSPF-like (`q4_ospf_failure`)

ns-3 has no OSPF module, so Ipv4GlobalRouting with per-interface metrics stands in for it. Right after each interface goes down or up, `Ipv4GlobalRoutingHelper::RecomputeRoutingTables()` rebuilds every table. With metric 2 on the fast links and 9 on the slow ones, the fast path costs 4 x 2 = 8 against 27 for the slow one, so R1 starts out sending LAN B traffic via R3 (10.54.13.2). After R3-R5 fails at 18 s it switches to R2 (10.54.12.2), and after the restore at 43 s it returns to R3. `results/ospf-metric2/ospf-routes.txt` holds every router's table at 14, 25 and 55 s, and `grep -n "10.54.7.0" results/ospf-metric2/ospf-routes.txt` shows R1's entry. The console prints both recompute calls.

On the fast path the sink gets about 6.26 MB every 2 s (roughly 25 Mbps), on the slow path 4.8 MB every 2 s, which is the 20 Mbps link rate. All 300 MiB arrive (314572800 bytes), loss is 0.006% and average delay 22.8 ms.

Setting every fast metric to 8 makes the fast path cost 32, so the 27-cost slow path wins from the start. R1 uses R2 at 14, 25 and 55 s, the R3-R5 failure changes nothing, loss is zero, average delay is 30.8 ms and goodput 19.3 Mbps. The stop time went to 160 s because the slow path needs about 132 s for the file.

Ideone cannot build ns-3, so a link there can only show the source of `scratch/q4_ospf_failure.cc`.

## (d) ARP and fragmentation (`finalquestion`)

MTUs are 4000 on the LANs, 1400 on Core 1 and 900 on Core 2. Decoded captures are in `results/fq-3000-decoded.txt` and `results/fq-600-decoded.txt` (tcpdump -v), and `results/fq-3000/console.txt` lists each send, receive and echo.

Each LAN shows an ARP request and reply for its router and host: Host A asks for R1 at 2.009 s, R3 asks for Host B at 2.018 s, and the reverse lookups happen when the echo comes back.

A 3000-byte datagram becomes a 3028-byte IP packet and crosses LAN A whole. R1 splits it for Core 1 into three fragments at offsets 0, 1376 and 2752, with total lengths 1396, 1396 and 276 and the more-fragments flag set on the first two. R2 then re-fragments for Core 2 into five fragments at offsets 0, 880, 1376, 2256 and 2752, with lengths 900, 516, 900, 516 and 276, because each 1396-byte piece carries 1376 bytes of payload that splits into 880 and 496. The 276-byte piece already fits. All five share the original IP identification, and Host B reassembles them.

The echo takes a different shape. Host B sends a fresh 3028-byte packet and R3 cuts it for Core 2 into four fragments (offsets 0, 880, 1760 and 2640, lengths 900, 900, 900 and 388). Each already fits Core 1's 1400-byte MTU, so R2 forwards them untouched. That gives four fragments coming back against five going out, since routers only split packets and never merge them. Host A does the reassembly and gets 3000 bytes back.

The 600-byte run makes 628-byte packets, below every MTU, so nothing fragments.

All five datagrams are delivered and echoed, but only after raising ns-3's ARP pending queue from its default of 3 to 10 (`ArpCache::PendingQueueSize`). R3 hands Host B five fragments of the first datagram while ARP is still resolving, and the default queue keeps only three, so that first datagram never reassembles. `results/fq-3000-arpq3` is the run at the default (`--arpQueue=3`) and shows the loss. tcpdump prints `bad cksum 0` on every IP packet because ns-3 leaves checksums off by default.

## Notes on sources

The core manual `ns-3-manual.pdf` covers the error model used to fail links (`RateErrorModel`). The CSMA, bridge, OLSR, global routing and FlowMonitor helpers sit in the model library instead, so those parts were written against the 3.42 headers and checked by building and running them.
