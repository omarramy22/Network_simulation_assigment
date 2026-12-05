// CSCE 3312 - (c) OSPF-like routing (Ipv4GlobalRouting + interface metrics) with a link failure
// Run: ./ns3 run "scratch/q4_ospf_failure"                 (fast metric 2)
//      ./ns3 run "scratch/q4_ospf_failure --fastMetric=8 --stop=160"
#include "ns3/applications-module.h"
#include "ns3/bridge-module.h"
#include "ns3/core-module.h"
#include "ns3/csma-module.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/internet-module.h"
#include "ns3/network-module.h"
#include "ns3/point-to-point-module.h"

#include <iomanip>
#include <iostream>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("Q4Ospf");

static Ptr<PacketSink> g_sink;
static uint64_t g_prev = 0;

static void
Progress()
{
    uint64_t now = g_sink->GetTotalRx();
    std::cout << std::fixed << std::setprecision(1) << "t=" << std::setw(6)
              << Simulator::Now().GetSeconds() << " s  received=" << std::setw(10) << now
              << " B  (+" << (now - g_prev) << " B in last 2 s)\n";
    g_prev = now;
    Simulator::Schedule(Seconds(2), &Progress);
}

// Take both ends of a link down/up, then recompute global routes (the "SPF run").
static void
SetLink(Ptr<Node> a, uint32_t ifA, Ptr<Node> b, uint32_t ifB, bool up, std::string name)
{
    std::cout << std::fixed << std::setprecision(1) << "*** t=" << Simulator::Now().GetSeconds()
              << " s  link " << name << (up ? " RESTORED" : " FAILS")
              << " -> Ipv4GlobalRoutingHelper::RecomputeRoutingTables() ***\n";
    for (auto [n, i] : {std::pair{a, ifA}, std::pair{b, ifB}})
    {
        Ptr<Ipv4> ip = n->GetObject<Ipv4>();
        up ? ip->SetUp(i) : ip->SetDown(i);
    }
    Ipv4GlobalRoutingHelper::RecomputeRoutingTables();
}

int
main(int argc, char* argv[])
{
    uint32_t fastMetric = 2, slowMetric = 9, maxMiB = 300;
    double stop = 115, failAt = 18, restoreAt = 43;
    CommandLine cmd(__FILE__);
    cmd.AddValue("fastMetric", "Metric of every fast-path core link", fastMetric);
    cmd.AddValue("slowMetric", "Metric of every slow-path core link", slowMetric);
    cmd.AddValue("stop", "Stop time (s)", stop);
    cmd.AddValue("maxMiB", "File size (MiB)", maxMiB);
    cmd.Parse(argc, argv);
    uint64_t maxBytes = uint64_t(maxMiB) * 1024 * 1024;

    Config::SetDefault("ns3::TcpSocket::SegmentSize", UintegerValue(1448));

    NodeContainer r; // R1..R7 = Get(0..6)
    r.Create(7);
    Ptr<Node> hostA = CreateObject<Node>();
    Ptr<Node> hostB = CreateObject<Node>();
    Ptr<Node> swA = CreateObject<Node>();
    Ptr<Node> swB = CreateObject<Node>();

    InternetStackHelper stack; // default list: static (hosts' default routes) + global
    stack.Install(r);
    stack.Install(hostA);
    stack.Install(hostB);

    CsmaHelper csma;
    csma.SetChannelAttribute("DataRate", DataRateValue(DataRate("100Mbps")));
    csma.SetChannelAttribute("Delay", TimeValue(MicroSeconds(8)));
    BridgeHelper bridge;
    auto makeLan = [&](Ptr<Node> sw, Ptr<Node> router, Ptr<Node> host, const char* net) {
        NetDeviceContainer ports, ends;
        for (Ptr<Node> m : {router, host})
        {
            NetDeviceContainer l = csma.Install(NodeContainer(m, sw));
            ends.Add(l.Get(0));
            ports.Add(l.Get(1));
        }
        bridge.Install(sw, ports);
        Ipv4AddressHelper a;
        a.SetBase(net, "255.255.255.0");
        a.Assign(ends);
    };
    makeLan(swA, r.Get(0), hostA, "10.54.1.0");
    makeLan(swB, r.Get(6), hostB, "10.54.7.0");

    PointToPointHelper slow, fast;
    slow.SetDeviceAttribute("DataRate", StringValue("20Mbps"));
    slow.SetChannelAttribute("Delay", StringValue("5ms"));
    fast.SetDeviceAttribute("DataRate", StringValue("60Mbps"));
    fast.SetChannelAttribute("Delay", StringValue("5ms"));

    uint32_t if35[2] = {0, 0}; // interface indices of the R3-R5 link
    auto link = [&](int a, int b, const char* net, bool isFast) {
        NetDeviceContainer d = (isFast ? fast : slow).Install(r.Get(a - 1), r.Get(b - 1));
        Ipv4AddressHelper h;
        h.SetBase(net, "255.255.255.252");
        Ipv4InterfaceContainer ic = h.Assign(d);
        uint32_t m = isFast ? fastMetric : slowMetric;
        ic.Get(0).first->SetMetric(ic.Get(0).second, m); // per-interface metric, both ends
        ic.Get(1).first->SetMetric(ic.Get(1).second, m);
        if (a == 3 && b == 5)
        {
            if35[0] = ic.Get(0).second;
            if35[1] = ic.Get(1).second;
        }
    };
    link(1, 2, "10.54.12.0", false);
    link(2, 4, "10.54.24.0", false);
    link(4, 7, "10.54.47.0", false);
    link(1, 3, "10.54.13.0", true);
    link(3, 5, "10.54.35.0", true);
    link(5, 6, "10.54.56.0", true);
    link(6, 7, "10.54.67.0", true);

    Ipv4StaticRoutingHelper sh;
    sh.GetStaticRouting(hostA->GetObject<Ipv4>())
        ->SetDefaultRoute(Ipv4Address("10.54.1.1"), 1);
    sh.GetStaticRouting(hostB->GetObject<Ipv4>())
        ->SetDefaultRoute(Ipv4Address("10.54.7.1"), 1);

    Ipv4GlobalRoutingHelper::PopulateRoutingTables();

    Ptr<OutputStreamWrapper> rt = Create<OutputStreamWrapper>("ospf-routes.txt", std::ios::out);
    for (double t : {14.0, 25.0, 55.0})
    {
        Simulator::Schedule(Seconds(t - 0.01), [rt, t]() {
            *rt->GetStream() << "\n######## t = " << t << " s ########\n";
        });
        for (int i = 0; i < 7; ++i)
        {
            Ipv4RoutingHelper::PrintRoutingTableAt(Seconds(t + 0.001 * i), r.Get(i), rt);
        }
    }

    uint16_t port = 9;
    PacketSinkHelper sinkH("ns3::TcpSocketFactory",
                           InetSocketAddress(Ipv4Address::GetAny(), port));
    ApplicationContainer sink = sinkH.Install(hostB);
    sink.Start(Seconds(1.0));
    sink.Stop(Seconds(stop));
    g_sink = sink.Get(0)->GetObject<PacketSink>();

    BulkSendHelper bulk("ns3::TcpSocketFactory",
                        InetSocketAddress(Ipv4Address("10.54.7.2"), port));
    bulk.SetAttribute("MaxBytes", UintegerValue(maxBytes));
    bulk.SetAttribute("SendSize", UintegerValue(1448));
    ApplicationContainer src = bulk.Install(hostA);
    src.Start(Seconds(1.2));
    src.Stop(Seconds(stop));

    Simulator::Schedule(Seconds(failAt), &SetLink, r.Get(2), if35[0], r.Get(4), if35[1], false,
                        std::string("R3-R5"));
    Simulator::Schedule(Seconds(restoreAt), &SetLink, r.Get(2), if35[0], r.Get(4), if35[1], true,
                        std::string("R3-R5"));
    Simulator::Schedule(Seconds(2), &Progress);

    FlowMonitorHelper fmh;
    Ptr<FlowMonitor> mon = fmh.InstallAll();

    Simulator::Stop(Seconds(stop));
    Simulator::Run();

    mon->CheckForLostPackets();
    auto cls = DynamicCast<Ipv4FlowClassifier>(fmh.GetClassifier());
    uint64_t tx = 0, rx = 0, txB = 0, rxB = 0;
    double dSum = 0, tpDur = 0;
    std::cout << "\n=== FlowMonitor ===\n";
    for (const auto& [id, s] : mon->GetFlowStats())
    {
        auto t = cls->FindFlow(id);
        double dur = s.timeLastRxPacket.GetSeconds() - s.timeFirstTxPacket.GetSeconds();
        std::cout << "Flow " << id << " " << t.sourceAddress << ":" << t.sourcePort << " -> "
                  << t.destinationAddress << ":" << t.destinationPort << "\n"
                  << "  txPackets=" << s.txPackets << " rxPackets=" << s.rxPackets
                  << " txBytes=" << s.txBytes << " rxBytes=" << s.rxBytes << "\n"
                  << std::fixed << std::setprecision(3) << "  throughput="
                  << (dur > 0 ? s.rxBytes * 8.0 / dur / 1e6 : 0) << " Mbps"
                  << " meanDelay="
                  << (s.rxPackets ? s.delaySum.GetMilliSeconds() * 1.0 / s.rxPackets : 0)
                  << " ms loss="
                  << (s.txPackets ? 100.0 * (s.txPackets - s.rxPackets) / s.txPackets : 0)
                  << " %\n";
        tx += s.txPackets;
        rx += s.rxPackets;
        txB += s.txBytes;
        rxB += s.rxBytes;
        dSum += s.delaySum.GetSeconds();
        if (t.destinationPort == port)
        {
            tpDur = dur;
        }
    }
    std::cout << "TOTAL txPackets=" << tx << " rxPackets=" << rx << " txBytes=" << txB
              << " rxBytes=" << rxB << " lost=" << (tx - rx) << " ("
              << (tx ? 100.0 * (tx - rx) / tx : 0) << " %)\n";
    std::cout << "SUMMARY avg delay=" << (rx ? dSum * 1000 / rx : 0) << " ms, goodput="
              << (tpDur > 0 ? g_sink->GetTotalRx() * 8.0 / tpDur / 1e6 : 0) << " Mbps\n";
    std::cout << "\nBytesReceived = " << g_sink->GetTotalRx() << " (expected " << maxBytes
              << " = " << maxMiB << " MiB)\n";
    std::cout << "Path cost: fast = 4 x " << fastMetric << " = " << 4 * fastMetric
              << ", slow = 3 x " << slowMetric << " = " << 3 * slowMetric << "\n";
    Simulator::Destroy();
    return 0;
}
