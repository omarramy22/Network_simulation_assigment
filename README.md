# CSCE 3312 - Network Simulation Assignment (ns-3.42)

Environment: ns-3.42 (same release as `ns-3-manual.pdf`), Ubuntu 26.04 on WSL2, g++ 15.2, Release build.
All outputs referenced below are in `results/`. `run_all.sh` regenerates all of them.

Build/run (ns-3.42's `./ns3` wrapper does not start on Python 3.14, so cmake/ninja were used directly;
with an older Python `./ns3 run "scratch/<name> <args>"` is equivalent):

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

## Screenshots
All terminal screenshots are in `screenshots/` (ping 72/96 with the Ping log, (a) 64/48 MiB, (b) baseline and
`--fail1=24`, (c) metric 2 and 8, (d) 3000/600 B). The ping screenshots without log lines are in
`results/lan-ping-72|96/screenshot.png`.

## Ping LAN
Terminal screenshots: `results/lan-ping-72/screenshot.png`, `results/lan-ping-96/screenshot.png` (`demo.sh lan-ping --payload=<n> --stop=11` reproduces them). The Ping log component output (needs ns-3 built with `-DNS3_LOG=ON`; the Release build compiles logging out) is in `console-with-log.txt` in each folder, made with `ns3.42-lan-ping-default`; it timestamps each request and echo reply (first: sent 1.000000 s, reply 1.014198 s; later: 0.00008 s).
RTT of the first ping is 14.198 ms (72 B) / 14.208 ms (96 B); every later ping is 0.08 ms / 0.089 ms.
The first request triggers ARP in both directions (`lan-ping-72/lan-ping-0-0.pcap`: request/reply at
t=1.006 s, then n1 ARPs for n0 at 1.014 s before it can answer), so the first RTT is dominated by ARP
resolution. Later RTTs are pure serialization + propagation: the packet crosses two 80 Mbps links, so
2 x 2 x (100 B x 8 / 80 Mbps = 10 us + 8 us delay) ~ 72 us (+ headers/Ethernet framing) = 0.08 ms.
Going to 96 B adds 24 B x 8 / 80 Mbps x 4 = 9.6 us: RTT rises from 0.080 to 0.089 ms; the ARP penalty is unchanged.

## (a) Static routing (`q2c`)
- 64 MiB: BytesReceived = 67108864, completed at 19.88 s, 0 loss, ~29.7 Mbps (bottleneck 30 Mbps).
- 48 MiB: BytesReceived = 50331648, completed at 15.24 s, 0 loss, ~29.7 Mbps.
  Same throughput, completion time scales with file size (48/64 x 19.9 s ~ 15.2 s).
- Forward data flows R1->R3->R5->R6, ACKs R6->R4->R2->R1 (per-link counters in `console.txt`; the
  R1->R2, R3->R1 ... reverse directions carry no data). They differ because routes are per-destination:
  Host B's address is routed along the R1-R3-R5-R6 chain, Host A's along R6-R4-R2-R1, exactly as the
  static-route table prescribes; IP forwarding does not require symmetric paths.
- FlowMonitor loss is 0 here, so the full transfer completed (it only reports loss for packets still in
  flight at stop time, and there are none).
- Topology (editable draw.io file: `q2c-topology.drawio`, open in diagrams.net and export PNG):

```
LAN A 10.22.1.0/24 (CSMA 80 Mbps, 8 us)            LAN B 10.22.6.0/24 (CSMA 80 Mbps, 8 us)
HostA .2 - SwA - R1 .1                                  R6 .1 - SwB - HostB .2
  R1-R2 10.22.12.0/30   R1-R3 10.22.13.0/30   R2-R3 10.22.23.0/30   R2-R4 10.22.24.0/30
  R3-R5 10.22.35.0/30   R4-R5 10.22.45.0/30   R4-R6 10.22.46.0/30   R5-R6 10.22.56.0/30
  all core links PointToPoint 30 Mbps, 4 ms; .1 = lower-numbered router
forward:  A -> R1 -> R3 -> R5 -> R6 -> B        return: B -> R6 -> R4 -> R2 -> R1 -> A
```

## (b) OLSR (`part3_olsr`)
- Routers run OLSR (priority 10); no routes are installed manually. The LANs are announced with OLSR
  HNA entries (configuration, not route installation) and the LAN interfaces are excluded from OLSR.
  Hosts use static default routes.
- OLSR timers are shortened (Hello 0.5 s, TC 1 s, HNA 1 s instead of 2/5/5 s) so the LAN routes are
  learned sooner. The SYNs at 1.2 s and 4.2 s are still lost while OLSR converges, and the handshake
  succeeds at the 10.2 s retry. TCP itself uses its defaults (no timeout tuning).
- Baseline: transfer starts ~10.2 s and runs at ~19.3 Mbps (the 20 Mbps core). R2-R4 fails at 20 s:
  progress drops to ~0 for 2 s (22 s sample +1448 B) and is partial in the next (24 s), then the
  3-hop path R1-R3-R5-R4 carries the transfer at full rate from 26 s. Restore at 32 s: no visible dip
  (the fallback path already runs at link rate). R1-R2 fails at 50 s: ~3 s stall (52 s sample +14 KB),
  resumes via R3-R5 at 54-56 s; restore at 62 s. Transfer ends ~98 s, BytesReceived = 188743680
  (180 MiB), full file received; routing snapshots in `olsr-routes.txt`, 166 lost packets (TCP retransmitted).
  Snapshots (R1 route to LAN B, `olsr-routes.txt`): via R2 (2-hop path) at 16, 40, 74 s; via R3 (3-hop
  fallback R1-R3-R5-R4) at 28 s and 58 s, as expected.
- `--fail1=24`: the transfer has run 4 s longer when the first failure hits; one fully stalled 2 s
  sample (26 s), same recovery, same end time and nearly identical loss (167 vs 166).

## (c) OSPF-like (`q4_ospf_failure`)
Ipv4GlobalRouting with per-interface metrics (not real OSPF); routes are recomputed with
`Ipv4GlobalRoutingHelper::RecomputeRoutingTables()` right after the interface goes down/up.
- Costs: fast = 4 x 2 = 8, slow = 3 x 9 = 27 -> fast path first. At 14 s R1 routes LAN B via R3
  (10.54.13.2), at 25 s via R2 (10.54.12.2, slow path), at 55 s via R3 again (`ospf-routes.txt`).
- Evidence of recomputation: `results/ospf-metric2/ospf-routes.txt` holds every router's table at
  t = 14, 25 and 55 s (`results/ospf-metric8/ospf-routes.txt` for the metric-8 run). R1's entry for LAN B
  (10.54.7.0/24) is `10.54.13.2` (via R3, fast) at 14 s, `10.54.12.2` (via R2, slow) at 25 s and
  `10.54.13.2` again at 55 s. The console shows both `RecomputeRoutingTables()` calls (18 s, 43 s).
  Quick check: `grep -n "10.54.7.0" results/ospf-metric2/ospf-routes.txt`.
- Metric 2: ~6.26 MB / 2 s (~25 Mbps, limited by the single TCP flow / 60 Mbps links) before failure,
  ~4.8 MB / 2 s (the slow 20 Mbps path) during, back after 43 s; BytesReceived = 314572800 (300 MiB),
  loss 0.006 %, average delay 22.8 ms.
- All fast metrics = 8: fast = 32 > slow = 27, so the slow path is preferred from the start (R1 routes
  via R2 at 14, 25 and 55 s), the failure of R3-R5 has no effect, 0 loss, avg delay 30.8 ms, 19.3 Mbps.
- Ideone: the code needs ns-3, which Ideone cannot compile; upload the file there yourself if the grader still wants a link.

## (d) ARP and fragmentation (`finalquestion`)
MTUs: LAN 4000, Core 1 1400, Core 2 900. Decoded captures: `fq-3000-decoded.txt` (`tcpdump -v`).
- ARP: each LAN shows request/reply for the router/host pair (e.g. 10.66.1.2 -> 10.66.1.1 at 2.009 s,
  10.66.3.1 -> 10.66.3.2 at 2.018 s, and the reverse lookups when the echo comes back).
- 3000 B datagram (3008 B IP payload, total length 3028): not fragmented on LAN A (<= 4000).
  Core 1: R1 fragments to 3 pieces, offsets 0/1376/2752, total lengths 1396/1396/276, MF=1,1,0.
  Core 2: R2 re-fragments to 5 pieces: offsets 0, 880, 1376, 2256, 2752 with
  lengths 900, 516, 900, 516, 276 (each 1396-byte fragment becomes 880 + 496 bytes of payload; the 276
  fragment fits). All fragments keep the original IP identification (id 0, 1, ...). Host B reassembles.
- Echo return: B sends one 3028-byte datagram; R3 fragments for Core 2 to 4 pieces (offsets 0, 880,
  1760, 2640; lengths 900, 900, 900, 388). All fit Core 1's MTU, so R2 forwards them unchanged: the
  return pattern (4 fragments) differs from the forward one (5), because fragments are never merged
  by routers, only reassembled by the destination. Host A reassembles; the echo is 3000 B.
- 600 B (`fq-600`): 628-byte IP packets, below every MTU: no fragments anywhere.
- All 5 datagrams are delivered and echoed. Caveat: ns-3's ARP cache keeps only 3 packets pending while
  resolving an address; at R3/Host B the first datagram produces 5 fragments, so with the default queue
  the first datagram is lost (`fq-3000-arpq3`, run with `--arpQueue=3`). The default here is
  `ArpCache::PendingQueueSize = 10`.
- `bad cksum 0` in tcpdump is expected: ns-3 does not compute IP checksums unless enabled.

## Notes on sources
`ns-3-manual.pdf` (core manual) documents the error model used for the link failures
(`RateErrorModel`), but not the CSMA/bridge/OLSR/global-routing/FlowMonitor helpers used here; those
were written against the ns-3.42 headers/model library and validated by building and running.
