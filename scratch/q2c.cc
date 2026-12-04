// CSCE 3312 - (a) Static routing + TCP file transfer, 2 LANs, 6 routers
// Run: ./ns3 run "scratch/q2c --maxMiB=64"   (and --maxMiB=48)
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
#include <map>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("Q2C");

static std::map<std::string, uint64_t> g_linkBytes; // bytes sent per link direction
static std::map<std::string, uint64_t> g_linkPkts;
static uint64_t g_rx = 0;
static double g_doneAt = -1;
static uint64_t g_max = 0;

static void
LinkTx(std::string name, Ptr<const Packet> p)
{
    g_linkBytes[name] += p->GetSize();
    g_linkPkts[name]++;
}

static void
SinkRx(Ptr<const Packet> p, const Address&)
{
    g_rx += p->GetSize();
    if (g_doneAt < 0 && g_rx >= g_max)
    {
        g_doneAt = Simulator::Now().GetSeconds();
    }
}

// Static route on node n to net/mask via nh; outgoing interface = the one sharing nh's subnet.
static void
AddRoute(Ptr<Node> n, const char* net, const char* mask, Ipv4Address nh)
{
    Ptr<Ipv4> ip = n->GetObject<Ipv4>();
    int32_t ifc = -1;
    for (uint32_t i = 0; i < ip->GetNInterfaces(); ++i)
    {
        for (uint32_t j = 0; j < ip->GetNAddresses(i); ++j)
        {
            Ipv4InterfaceAddress a = ip->GetAddress(i, j);
            if (a.GetLocal().CombineMask(a.GetMask()) == nh.CombineMask(a.GetMask()))
            {
                ifc = i;
            }
        }
    }
    NS_ABORT_MSG_IF(ifc < 0, "no interface towards next hop");
    Ipv4StaticRoutingHelper h;
    h.GetStaticRouting(ip)->AddNetworkRouteTo(Ipv4Address(net), Ipv4Mask(mask), nh, ifc);
}

int
main(int argc, char* argv[])
{
    uint32_t maxMiB = 64;
    double stop = 45.0;
    CommandLine cmd(__FILE__);
    cmd.AddValue("maxMiB", "File size in MiB", maxMiB);
    cmd.AddValue("stop", "Stop time (s)", stop);
    cmd.Parse(argc, argv);
    g_max = uint64_t(maxMiB) * 1024 * 1024;

    Config::SetDefault("ns3::TcpSocket::SegmentSize", UintegerValue(1448));

    NodeContainer r; // r.Get(0)=R1 ... r.Get(5)=R6
    r.Create(6);
    Ptr<Node> hostA = CreateObject<Node>();
    Ptr<Node> hostB = CreateObject<Node>();
    Ptr<Node> swA = CreateObject<Node>();
    Ptr<Node> swB = CreateObject<Node>();

    InternetStackHelper stack; // static routing only (no routing helper changes needed)
    stack.Install(r);
    stack.Install(hostA);
    stack.Install(hostB);

    // ---- LANs: CSMA 80 Mbps / 8 us, joined by a bridge ----
    CsmaHelper csma;
    csma.SetChannelAttribute("DataRate", DataRateValue(DataRate("80Mbps")));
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
        a.SetBase(net, "255.255.255.0"); // router .1, host .2
        a.Assign(ends);
    };
    makeLan(swA, r.Get(0), hostA, "10.22.1.0");
    makeLan(swB, r.Get(5), hostB, "10.22.6.0");

    // ---- Core: P2P 30 Mbps / 4 ms ----
    PointToPointHelper pp;
    pp.SetDeviceAttribute("DataRate", StringValue("30Mbps"));
    pp.SetChannelAttribute("Delay", StringValue("4ms"));
    std::map<std::pair<int, int>, Ipv4Address> adr; // adr[{a,b}] = address of a on link a-b
    auto link = [&](int a, int b, const char* net) {
        NetDeviceContainer d = pp.Install(r.Get(a - 1), r.Get(b - 1));
        Ipv4AddressHelper h;
        h.SetBase(net, "255.255.255.252"); // lower-numbered router gets .1
        Ipv4InterfaceContainer i = h.Assign(d);
        adr[{a, b}] = i.GetAddress(0);
        adr[{b, a}] = i.GetAddress(1);
        d.Get(0)->TraceConnectWithoutContext(
            "MacTx",
            MakeBoundCallback(&LinkTx, "R" + std::to_string(a) + "->R" + std::to_string(b)));
        d.Get(1)->TraceConnectWithoutContext(
            "MacTx",
            MakeBoundCallback(&LinkTx, "R" + std::to_string(b) + "->R" + std::to_string(a)));
    };
    link(1, 2, "10.22.12.0");
    link(1, 3, "10.22.13.0");
    link(2, 3, "10.22.23.0");
    link(2, 4, "10.22.24.0");
    link(3, 5, "10.22.35.0");
    link(4, 5, "10.22.45.0");
    link(4, 6, "10.22.46.0");
    link(5, 6, "10.22.56.0");

    // ---- Manual static routes ----
    const char* A = "10.22.1.0";
    const char* B = "10.22.6.0";
    const char* M = "255.255.255.0";
    AddRoute(hostA, "0.0.0.0", "0.0.0.0", Ipv4Address("10.22.1.1"));
    AddRoute(hostB, "0.0.0.0", "0.0.0.0", Ipv4Address("10.22.6.1"));
    // forward path R1 -> R3 -> R5 -> R6
    AddRoute(r.Get(0), B, M, adr[{3, 1}]);
    AddRoute(r.Get(2), B, M, adr[{5, 3}]);
    AddRoute(r.Get(4), B, M, adr[{6, 5}]);
    // return path R6 -> R4 -> R2 -> R1
    AddRoute(r.Get(5), A, M, adr[{4, 6}]);
    AddRoute(r.Get(3), A, M, adr[{2, 4}]);
    AddRoute(r.Get(1), A, M, adr[{1, 2}]);
    // remaining routes from the assignment table
    AddRoute(r.Get(1), B, M, adr[{4, 2}]);
    AddRoute(r.Get(2), A, M, adr[{1, 3}]);
    AddRoute(r.Get(3), B, M, adr[{6, 4}]);
    AddRoute(r.Get(4), A, M, adr[{3, 5}]);

    Ptr<OutputStreamWrapper> rt = Create<OutputStreamWrapper>("q2c-routes.txt", std::ios::out);
    Ipv4RoutingHelper::PrintRoutingTableAllAt(Seconds(0.5), rt);

    // ---- Applications ----
    uint16_t port = 9;
    PacketSinkHelper sinkH("ns3::TcpSocketFactory",
                           InetSocketAddress(Ipv4Address::GetAny(), port));
    ApplicationContainer sink = sinkH.Install(hostB);
    sink.Start(Seconds(1.0));
    sink.Stop(Seconds(stop));
    sink.Get(0)->TraceConnectWithoutContext("Rx", MakeCallback(&SinkRx));

    BulkSendHelper bulk("ns3::TcpSocketFactory",
                        InetSocketAddress(Ipv4Address("10.22.6.2"), port));
    bulk.SetAttribute("MaxBytes", UintegerValue(g_max));
    bulk.SetAttribute("SendSize", UintegerValue(1448));
    ApplicationContainer src = bulk.Install(hostA);
    src.Start(Seconds(1.2));
    src.Stop(Seconds(stop));

    FlowMonitorHelper fmh;
    Ptr<FlowMonitor> mon = fmh.InstallAll();

    Simulator::Stop(Seconds(stop));
    Simulator::Run();

    mon->CheckForLostPackets();
    auto cls = DynamicCast<Ipv4FlowClassifier>(fmh.GetClassifier());
    uint64_t tx = 0, rx = 0, txB = 0, rxB = 0;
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
    }
    std::cout << "TOTAL txPackets=" << tx << " rxPackets=" << rx << " txBytes=" << txB
              << " rxBytes=" << rxB << " lost=" << (tx - rx) << "\n";

    std::cout << "\n=== Per-link transmitted bytes (forward = data, return = ACKs) ===\n";
    for (const auto& [name, b] : g_linkBytes)
    {
        std::cout << "  " << name << "  " << g_linkPkts[name] << " pkts  " << b << " bytes\n";
    }

    std::cout << "\nBytesReceived = " << sink.Get(0)->GetObject<PacketSink>()->GetTotalRx()
              << " (expected " << g_max << " = " << maxMiB << " MiB)\n";
    std::cout << "Transfer completed at t = " << g_doneAt << " s\n";
    Simulator::Destroy();
    return 0;
}
