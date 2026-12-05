// CSCE 3312 - (b) OLSR dynamic routing with two link failures
// Run: ./ns3 run "scratch/part3_olsr"                 (baseline, first failure at 20 s)
//      ./ns3 run "scratch/part3_olsr --fail1=24"      (delayed first failure)
#include "ns3/applications-module.h"
#include "ns3/bridge-module.h"
#include "ns3/core-module.h"
#include "ns3/csma-module.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/internet-module.h"
#include "ns3/network-module.h"
#include "ns3/olsr-helper.h"
#include "ns3/olsr-routing-protocol.h"
#include "ns3/point-to-point-module.h"

#include <iomanip>
#include <iostream>
#include <map>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("Part3Olsr");

static Ptr<PacketSink> g_sink;
static uint64_t g_prev = 0;
static uint64_t g_max = 0;

static void
Progress()
{
    uint64_t now = g_sink->GetTotalRx();
    std::cout << std::fixed << std::setprecision(1) << "t=" << std::setw(6)
              << Simulator::Now().GetSeconds() << " s  received=" << std::setw(10) << now
              << " B  (+" << (now - g_prev) << " B in last 2 s)"
              << (now == g_prev ? (now == g_max ? "   <-- transfer complete" : "   <-- STALLED") : "") << "\n";
    bool done = (now == g_prev && now == g_max); // print "complete" once, then stop
    g_prev = now;
    if (!done)
    {
        Simulator::Schedule(Seconds(2), &Progress);
    }
}

// Two-way failure: drop everything received on both ends of the link.
struct Failure
{
    Ptr<RateErrorModel> a, b;
};

static Failure
MakeFailure(NetDeviceContainer d)
{
    Failure f;
    f.a = CreateObject<RateErrorModel>();
    f.b = CreateObject<RateErrorModel>();
    for (auto em : {f.a, f.b})
    {
        em->SetAttribute("ErrorUnit", EnumValue(RateErrorModel::ERROR_UNIT_PACKET));
        em->SetAttribute("ErrorRate", DoubleValue(1.0));
        em->Disable();
    }
    d.Get(0)->SetAttribute("ReceiveErrorModel", PointerValue(f.a));
    d.Get(1)->SetAttribute("ReceiveErrorModel", PointerValue(f.b));
    return f;
}

static void
SetLink(Failure f, bool down, std::string name)
{
    std::cout << std::fixed << std::setprecision(1) << "*** t=" << Simulator::Now().GetSeconds()
              << " s  link " << name << (down ? " FAILS" : " RESTORED") << " ***\n";
    for (auto em : {f.a, f.b})
    {
        down ? em->Enable() : em->Disable();
    }
}

int
main(int argc, char* argv[])
{
    double fail1 = 20, restore1 = 32, fail2 = 50, restore2 = 62, stop = 140;
    uint32_t maxMiB = 180;
    bool pcap = false;
    CommandLine cmd(__FILE__);
    cmd.AddValue("fail1", "R2-R4 failure time (s)", fail1);
    cmd.AddValue("restore1", "R2-R4 restore time (s)", restore1);
    cmd.AddValue("fail2", "R1-R2 failure time (s)", fail2);
    cmd.AddValue("restore2", "R1-R2 restore time (s)", restore2);
    cmd.AddValue("stop", "Stop time (s)", stop);
    cmd.AddValue("maxMiB", "File size (MiB)", maxMiB);
    cmd.AddValue("pcap", "Write PCAPs on both LANs", pcap);
    cmd.Parse(argc, argv);
    uint64_t maxBytes = uint64_t(maxMiB) * 1024 * 1024;
    g_max = maxBytes;

    Config::SetDefault("ns3::TcpSocket::SegmentSize", UintegerValue(1448));

    NodeContainer r; // R1..R5 = Get(0..4)
    r.Create(5);
    Ptr<Node> hostA = CreateObject<Node>();
    Ptr<Node> hostB = CreateObject<Node>();
    Ptr<Node> swA = CreateObject<Node>();
    Ptr<Node> swB = CreateObject<Node>();

    // Routers: OLSR (priority 10) on top of a static table that stays empty. Hosts: plain stack.
    // Faster OLSR timers (defaults: Hello 2 s, TC 5 s, HNA 5 s) so the LAN routes exist before the
    // first TCP SYN retry (4.2 s); TCP itself stays at its defaults.
    OlsrHelper olsrH;
    olsrH.Set("HelloInterval", TimeValue(Seconds(0.5)));
    olsrH.Set("TcInterval", TimeValue(Seconds(1)));
    olsrH.Set("HnaInterval", TimeValue(Seconds(1)));
    Ipv4StaticRoutingHelper staticH;
    Ipv4ListRoutingHelper list;
    list.Add(staticH, 0);
    list.Add(olsrH, 10);
    InternetStackHelper routerStack;
    routerStack.SetRoutingHelper(list);
    routerStack.Install(r);
    InternetStackHelper().Install(NodeContainer(hostA, hostB));

    CsmaHelper csma;
    csma.SetChannelAttribute("DataRate", DataRateValue(DataRate("100Mbps")));
    csma.SetChannelAttribute("Delay", TimeValue(MicroSeconds(8)));
    BridgeHelper bridge;
    uint32_t lanIfRouter[2] = {0, 0};
    auto makeLan = [&](Ptr<Node> sw, Ptr<Node> router, Ptr<Node> host, const char* net, int idx) {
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
        Ipv4InterfaceContainer ic = a.Assign(ends);
        lanIfRouter[idx] = ic.Get(0).second;
    };
    makeLan(swA, r.Get(0), hostA, "10.33.1.0", 0);
    makeLan(swB, r.Get(3), hostB, "10.33.4.0", 1);

    PointToPointHelper pp;
    pp.SetDeviceAttribute("DataRate", StringValue("20Mbps"));
    pp.SetChannelAttribute("Delay", StringValue("5ms"));
    auto link = [&](int a, int b, const char* net) {
        NetDeviceContainer d = pp.Install(r.Get(a - 1), r.Get(b - 1));
        Ipv4AddressHelper h;
        h.SetBase(net, "255.255.255.252");
        h.Assign(d);
        return d;
    };
    NetDeviceContainer l12 = link(1, 2, "10.33.12.0");
    NetDeviceContainer l24 = link(2, 4, "10.33.24.0");
    link(1, 3, "10.33.13.0");
    link(3, 5, "10.33.35.0");
    link(4, 5, "10.33.45.0");

    // OLSR runs only on the core links; each LAN is announced to the mesh with an HNA entry.
    for (int idx = 0; idx < 2; ++idx)
    {
        Ptr<Node> router = r.Get(idx == 0 ? 0 : 3);
        Ptr<Ipv4> ip = router->GetObject<Ipv4>();
        Ptr<Ipv4ListRouting> lr = DynamicCast<Ipv4ListRouting>(ip->GetRoutingProtocol());
        Ptr<olsr::RoutingProtocol> proto;
        for (uint32_t k = 0; k < lr->GetNRoutingProtocols(); ++k)
        {
            int16_t prio;
            if (auto p = DynamicCast<olsr::RoutingProtocol>(lr->GetRoutingProtocol(k, prio)))
            {
                proto = p;
            }
        }
        proto->SetInterfaceExclusions({lanIfRouter[idx]});
        proto->AddHostNetworkAssociation(Ipv4Address(idx == 0 ? "10.33.1.0" : "10.33.4.0"),
                                         Ipv4Mask("255.255.255.0"));
    }

    // Hosts: default route towards their local router
    Ipv4StaticRoutingHelper sh;
    sh.GetStaticRouting(hostA->GetObject<Ipv4>())
        ->SetDefaultRoute(Ipv4Address("10.33.1.1"), 1);
    sh.GetStaticRouting(hostB->GetObject<Ipv4>())
        ->SetDefaultRoute(Ipv4Address("10.33.4.1"), 1);

    // Applications
    uint16_t port = 9;
    PacketSinkHelper sinkH("ns3::TcpSocketFactory",
                           InetSocketAddress(Ipv4Address::GetAny(), port));
    ApplicationContainer sink = sinkH.Install(hostB);
    sink.Start(Seconds(1.0));
    sink.Stop(Seconds(stop));
    g_sink = sink.Get(0)->GetObject<PacketSink>();

    BulkSendHelper bulk("ns3::TcpSocketFactory",
                        InetSocketAddress(Ipv4Address("10.33.4.2"), port));
    bulk.SetAttribute("MaxBytes", UintegerValue(maxBytes));
    bulk.SetAttribute("SendSize", UintegerValue(1448));
    ApplicationContainer src = bulk.Install(hostA);
    src.Start(Seconds(1.2));
    src.Stop(Seconds(stop));

    // Failures
    Failure f24 = MakeFailure(l24);
    Failure f12 = MakeFailure(l12);
    Simulator::Schedule(Seconds(fail1), &SetLink, f24, true, std::string("R2-R4"));
    Simulator::Schedule(Seconds(restore1), &SetLink, f24, false, std::string("R2-R4"));
    Simulator::Schedule(Seconds(fail2), &SetLink, f12, true, std::string("R1-R2"));
    Simulator::Schedule(Seconds(restore2), &SetLink, f12, false, std::string("R1-R2"));

    // OLSR routing tables to a file
    Ptr<OutputStreamWrapper> rt = Create<OutputStreamWrapper>("olsr-routes.txt", std::ios::out);
    for (double t : {16.0, 28.0, 40.0, 58.0, 74.0})
    {
        Simulator::Schedule(Seconds(t), [rt, t]() {
            *rt->GetStream() << "\n######## t = " << t << " s ########\n";
        });
        for (int i = 0; i < 5; ++i)
        {
            Ipv4RoutingHelper::PrintRoutingTableAt(Seconds(t + 0.001 * (i + 1)), r.Get(i), rt);
        }
    }

    Simulator::Schedule(Seconds(2), &Progress);
    if (pcap)
    {
        csma.EnablePcapAll("olsr-lan", true);
    }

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
                  << " ms lost=" << (s.txPackets - s.rxPackets) << "\n";
        tx += s.txPackets;
        rx += s.rxPackets;
        txB += s.txBytes;
        rxB += s.rxBytes;
    }
    std::cout << "TOTAL txPackets=" << tx << " rxPackets=" << rx << " txBytes=" << txB
              << " rxBytes=" << rxB << " lost=" << (tx - rx) << "\n";
    std::cout << "\nBytesReceived = " << g_sink->GetTotalRx() << " (expected " << maxBytes
              << " = " << maxMiB << " MiB) -> "
              << (g_sink->GetTotalRx() == maxBytes ? "FULL FILE RECEIVED" : "INCOMPLETE") << "\n";
    Simulator::Destroy();
    return 0;
}
