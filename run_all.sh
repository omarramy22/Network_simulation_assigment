D=~/ns-allinone-3.42/ns-3.42
export LD_LIBRARY_PATH=$D/build/lib
B=$D/build/scratch/ns3.42
O="/mnt/c/AUC/Fall 26/Networks/Assigment/results"
mkdir -p "$O"; cd "$O"
r(){ n=$1; shift; mkdir -p $n; (cd $n; /usr/bin/time -f "wall %es" $B-$1 "${@:2}" > console.txt 2>&1; tail -1 console.txt >/dev/null); }
r lan-ping-72 lan-ping --payload=72 --pcap=1
r lan-ping-96 lan-ping --payload=96 --pcap=1
r q2c-64 q2c --maxMiB=64
r q2c-48 q2c --maxMiB=48
r olsr-baseline part3_olsr
r olsr-fail24 part3_olsr --fail1=24
r ospf-metric2 q4_ospf_failure
r ospf-metric8 q4_ospf_failure --fastMetric=8 --stop=160
r fq-3000 finalquestion --size=3000
r fq-600 finalquestion --size=600
r fq-3000-arpq3 finalquestion --size=3000 --arpQueue=3
echo done
cd "$O/fq-3000"
for f in fq3000-lan-*.pcap fq3000-core*.pcap; do echo "=== $f"; tcpdump -nn -v -tt -r $f 2>/dev/null; done > ../fq-3000-decoded.txt
cd "$O/fq-3000-arpq3"; for f in fq3000q3-lan-*.pcap fq3000q3-core*.pcap; do echo "=== $f"; tcpdump -nn -v -tt -r $f 2>/dev/null; done > ../fq-3000-arpq3-decoded.txt
cd "$O/fq-600"
for f in fq600-lan-*.pcap fq600-core*.pcap; do echo "=== $f"; tcpdump -nn -v -tt -r $f 2>/dev/null; done > ../fq-600-decoded.txt
