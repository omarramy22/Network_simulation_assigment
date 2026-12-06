#include <algorithm>
#include <climits>
#include <cstdio>
#include <queue>
#include <vector>
using namespace std;

struct Link { int a, b, metric; double mbps; bool up; };

static vector<int> Spf(const vector<Link>& links, int src, int dst, int& cost)
{
    vector<int> dist(8, INT_MAX), prev(8, 0);
    priority_queue<pair<int, int>, vector<pair<int, int>>, greater<>> pq;
    dist[src] = 0;
    pq.push({0, src});
    while (!pq.empty())
    {
        auto [d, u] = pq.top();
        pq.pop();
        if (d > dist[u]) continue;
        for (const Link& l : links)
        {
            if (!l.up || (l.a != u && l.b != u)) continue;
            int v = (l.a == u) ? l.b : l.a;
            if (d + l.metric < dist[v]) { dist[v] = d + l.metric; prev[v] = u; pq.push({dist[v], v}); }
        }
    }
    cost = dist[dst];
    vector<int> path;
    if (cost == INT_MAX) return path;
    for (int v = dst; v; v = prev[v]) path.push_back(v);
    reverse(path.begin(), path.end());
    return path;
}

static double Bottleneck(const vector<Link>& links, const vector<int>& path)
{
    double m = 1e9;
    for (size_t i = 0; i + 1 < path.size(); ++i)
        for (const Link& l : links)
            if ((l.a == path[i] && l.b == path[i + 1]) || (l.b == path[i] && l.a == path[i + 1]))
                m = min(m, l.mbps);
    return m;
}

static void Run(int fastMetric, int slowMetric)
{
    vector<Link> links = {{1, 2, slowMetric, 20, true}, {2, 4, slowMetric, 20, true},
                          {4, 7, slowMetric, 20, true}, {1, 3, fastMetric, 60, true},
                          {3, 5, fastMetric, 60, true}, {5, 6, fastMetric, 60, true},
                          {6, 7, fastMetric, 60, true}};
    printf("=== fast metric %d, slow metric %d ===\n", fastMetric, slowMetric);
    const double events[3] = {0, 18, 43};
    const char* what[3] = {"start", "R3-R5 FAILS -> recompute", "R3-R5 RESTORED -> recompute"};
    for (int e = 0; e < 3; ++e)
    {
        if (e == 1) links[4].up = false;
        if (e == 2) links[4].up = true;
        int cost;
        vector<int> p = Spf(links, 1, 7, cost);
        printf("t=%4.0f s  %-28s R1->R7 cost %2d  path:", events[e], what[e], cost);
        for (int v : p) printf(" R%d", v);
        printf("  (bottleneck %.0f Mbps)\n", Bottleneck(links, p));
    }
    printf("Fast path cost = 4 x %d = %d, slow path cost = 3 x %d = %d\n\n", fastMetric,
           4 * fastMetric, slowMetric, 3 * slowMetric);
}

int main()
{
    Run(2, 9);  // default run of q4_ospf_failure
    Run(8, 9);  // --fastMetric=8
    return 0;
}
