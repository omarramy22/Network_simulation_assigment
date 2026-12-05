// CSCE 3312 - Starting point: ICMP ping over a CSMA LAN (n0 -- switch -- n1)
// Run: ./ns3 run "scratch/lan-ping --payload=72 --stop=11"
#include "ns3/applications-module.h"
#include "ns3/bridge-module.h"
#include "ns3/core-module.h"
#include "ns3/csma-module.h"
#include "ns3/internet-apps-module.h"
#include "ns3/internet-module.h"
#include "ns3/network-module.h"

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("LanPing");

// Put a host on the switch via its own CSMA segment; returns the host-side device.
static Ptr<NetDevice>
Attach(CsmaHelper& csma, Ptr<Node> host, Ptr<Node> sw, NetDeviceContainer& ports)
{
    NetDeviceContainer link = csma.Install(NodeContainer(host, sw));
    ports.Add(link.Get(1));
    return link.Get(0);
}

static void
SetIp(Ptr<NetDevice> dev, const char* addr)
{
    Ptr<Ipv4> ip = dev->GetNode()->GetObject<Ipv4>();
    int32_t ifc = ip->AddInterface(dev);
    ip->AddAddress(ifc, Ipv4InterfaceAddress(Ipv4Address(addr), Ipv4Mask("255.255.255.0")));
    ip->SetUp(ifc);
}

int
main(int argc, char* argv[])
{
    double stop = 11.0;
    uint32_t payload = 72;
    bool pcap = false;
    CommandLine cmd(__FILE__);
    cmd.AddValue("stop", "Simulation stop time (s)", stop);
    cmd.AddValue("payload", "ICMP payload size (bytes)", payload);
    cmd.AddValue("pcap", "Write PCAPs (shows the ARP exchange)", pcap);
    cmd.Parse(argc, argv);

    // Ping log component (needs a build with logging, e.g. -DNS3_LOG=ON); time/node prefixes added
    LogComponentEnable("Ping", (LogLevel)(LOG_LEVEL_INFO | LOG_PREFIX_TIME | LOG_PREFIX_NODE));
    LogComponentEnable("LanPing", LOG_LEVEL_INFO);

    NodeContainer hosts;
    hosts.Create(2);
    Ptr<Node> sw = CreateObject<Node>();

    CsmaHelper csma;
    csma.SetChannelAttribute("DataRate", DataRateValue(DataRate("80Mbps")));
    csma.SetChannelAttribute("Delay", TimeValue(MicroSeconds(8)));

    NetDeviceContainer ports;
    Ptr<NetDevice> d0 = Attach(csma, hosts.Get(0), sw, ports);
    Ptr<NetDevice> d1 = Attach(csma, hosts.Get(1), sw, ports);
    BridgeHelper bridge;
    bridge.Install(sw, ports);

    InternetStackHelper().Install(hosts);
    SetIp(d0, "10.44.7.10");
    SetIp(d1, "10.44.7.20");

    PingHelper ping(Ipv4Address("10.44.7.20"), Ipv4Address("10.44.7.10"));
    ping.SetAttribute("Interval", TimeValue(Seconds(0.8)));
    ping.SetAttribute("Size", UintegerValue(payload));
    ping.SetAttribute("Count", UintegerValue(0)); // unlimited until stop time
    ping.SetAttribute("VerboseMode", EnumValue(Ping::VERBOSE));
    ApplicationContainer app = ping.Install(hosts.Get(0));
    app.Start(Seconds(1.0));
    app.Stop(Seconds(stop));

    if (pcap)
    {
        csma.EnablePcapAll("lan-ping", true);
    }

    Simulator::Stop(Seconds(stop));
    Simulator::Run();
    Simulator::Destroy();
    return 0;
}
