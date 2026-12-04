// CSCE 3312 - (d) ARP and IP fragmentation trace audit
// Run: ./ns3 run "scratch/finalquestion --size=3000"  and  ./ns3 run "scratch/finalquestion --size=600"
#include "ns3/applications-module.h"
#include "ns3/bridge-module.h"
#include "ns3/core-module.h"
#include "ns3/csma-module.h"
#include "ns3/internet-module.h"
#include "ns3/network-module.h"
#include "ns3/point-to-point-module.h"

#include <iomanip>
#include <iostream>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("FinalQuestion");

// NS_LOG is compiled out of optimized builds, so print the events from trace sources.
static void
Show(std::string what, Ptr<const Packet> p)
{
    std::cout << std::fixed << std::setprecision(6) << Simulator::Now().GetSeconds() << " s  "
              << what << " " << p->GetSize() << " bytes\n";
}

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
    uint32_t size = 3000;
    uint32_t arpQueue = 10;
    CommandLine cmd(__FILE__);
    cmd.AddValue("size", "UDP echo payload size (bytes)", size);
    cmd.AddValue("arpQueue", "ARP pending-queue size (ns-3 default is 3)", arpQueue);
    cmd.Parse(argc, argv);
    // A 3000-byte datagram becomes 5 fragments at R3; while ARP for Host B is pending ns-3 keeps
    // only 3 packets, so with the default the first datagram never reassembles. Enlarge the queue.
    Config::SetDefault("ns3::ArpCache::PendingQueueSize", UintegerValue(arpQueue));
    std::string tag = "fq" + std::to_string(size) + (arpQueue == 3 ? "q3" : ""); // trace file prefix


    NodeContainer r; // R1,R2,R3
    r.Create(3);
    Ptr<Node> hostA = CreateObject<Node>();
    Ptr<Node> hostB = CreateObject<Node>();
    Ptr<Node> swA = CreateObject<Node>();
    Ptr<Node> swB = CreateObject<Node>();

    InternetStackHelper stack;
    stack.Install(r);
    stack.Install(hostA);
    stack.Install(hostB);

    // LANs: CSMA 100 Mbps, MTU 4000
    CsmaHelper csma;
    csma.SetChannelAttribute("DataRate", DataRateValue(DataRate("100Mbps")));
    csma.SetDeviceAttribute("Mtu", UintegerValue(4000));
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
    makeLan(swA, r.Get(0), hostA, "10.66.1.0");
    makeLan(swB, r.Get(2), hostB, "10.66.3.0");

    // Core: P2P 50 Mbps; MTU 1400 (R1-R2) and 900 (R2-R3)
    PointToPointHelper core1, core2;
    core1.SetDeviceAttribute("DataRate", StringValue("50Mbps"));
    core1.SetDeviceAttribute("Mtu", UintegerValue(1400));
    core2.SetDeviceAttribute("DataRate", StringValue("50Mbps"));
    core2.SetDeviceAttribute("Mtu", UintegerValue(900));
    Ipv4AddressHelper h1, h2;
    h1.SetBase("10.66.12.0", "255.255.255.252");
    h2.SetBase("10.66.23.0", "255.255.255.252");
    NetDeviceContainer d12 = core1.Install(r.Get(0), r.Get(1));
    NetDeviceContainer d23 = core2.Install(r.Get(1), r.Get(2));
    h1.Assign(d12); // R1=.1 R2=.2
    h2.Assign(d23); // R2=.1 R3=.2

    // Static routes
    const char* M = "255.255.255.0";
    AddRoute(hostA, "0.0.0.0", "0.0.0.0", Ipv4Address("10.66.1.1"));
    AddRoute(r.Get(0), "10.66.3.0", M, Ipv4Address("10.66.12.2"));
    AddRoute(r.Get(1), "10.66.1.0", M, Ipv4Address("10.66.12.1"));
    AddRoute(r.Get(1), "10.66.3.0", M, Ipv4Address("10.66.23.2"));
    AddRoute(r.Get(2), "10.66.1.0", M, Ipv4Address("10.66.23.1"));
    AddRoute(hostB, "0.0.0.0", "0.0.0.0", Ipv4Address("10.66.3.1"));

    Ptr<OutputStreamWrapper> rt =
        Create<OutputStreamWrapper>(tag + "-routes.txt", std::ios::out);
    Ipv4RoutingHelper::PrintRoutingTableAllAt(Seconds(1.5), rt);

    // Applications
    UdpEchoServerHelper server(9);
    ApplicationContainer sa = server.Install(hostB);
    sa.Start(Seconds(1.0));
    sa.Stop(Seconds(12.0));
    UdpEchoClientHelper client(Ipv4Address("10.66.3.2"), 9);
    client.SetAttribute("MaxPackets", UintegerValue(5));
    client.SetAttribute("Interval", TimeValue(Seconds(1.0)));
    client.SetAttribute("PacketSize", UintegerValue(size));
    ApplicationContainer ca = client.Install(hostA);
    ca.Start(Seconds(2.0));
    ca.Stop(Seconds(12.0));

    sa.Get(0)->TraceConnectWithoutContext("Rx", MakeBoundCallback(&Show, std::string("B server received")));
    ca.Get(0)->TraceConnectWithoutContext("Tx", MakeBoundCallback(&Show, std::string("A client sent    ")));
    ca.Get(0)->TraceConnectWithoutContext("Rx", MakeBoundCallback(&Show, std::string("A client received echo")));

    // ASCII + PCAP on both LANs and both core links (promiscuous: every port of each segment)
    AsciiTraceHelper ascii;
    csma.EnableAsciiAll(ascii.CreateFileStream(tag + "-lan.tr"));
    core1.EnableAscii(ascii.CreateFileStream(tag + "-core1.tr"), d12);
    core2.EnableAscii(ascii.CreateFileStream(tag + "-core2.tr"), d23);
    csma.EnablePcapAll(tag + "-lan", true);
    core1.EnablePcap(tag + "-core1", d12, true);
    core2.EnablePcap(tag + "-core2", d23, true);

    Simulator::Stop(Seconds(12.0));
    Simulator::Run();
    Simulator::Destroy();
    return 0;
}
