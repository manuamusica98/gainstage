// Liest einen GAINSTAGE-REPORT v1 (Text) und gibt kanonische Empfehlungen aus (fuer den Paritaetstest mit Python).
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include "../Source/Advisor.h"
#include <fstream>
#include <iostream>
#include <sstream>

static std::vector<std::string> split (const std::string& s, const std::string& d)
{
    std::vector<std::string> o; size_t p = 0;
    for (;;) { auto q = s.find (d, p); if (q == std::string::npos) { o.push_back (s.substr (p)); break; } o.push_back (s.substr (p, q - p)); p = q + d.size(); }
    return o;
}
std::vector<gs::InstanceInfo> parseReport (const std::string& text)
{
    std::vector<gs::InstanceInfo> v; std::istringstream is (text); std::string line; int id = 1;
    while (std::getline (is, line))
    {
        if (line.find (" | ") == std::string::npos || line.rfind ("Name |", 0) == 0 || line.rfind ("Datum:", 0) == 0 || line.rfind ("SUMME:", 0) == 0) continue;
        auto p = split (line, " | ");
        if (p.size() < 13) continue;
        gs::InstanceInfo i; i.id = id++; i.name = p[0]; i.type = p[1];
        auto pos = i.name.find (" [inaktiv]"); if (pos != std::string::npos) { i.name.erase (pos); i.active = false; }
        auto& s = i.snap; s.valid = true;
        s.lufsI = std::stof (p[2]); s.rmsMean = std::stof (p[3]); s.samplePeak = std::stof (p[4]); s.truePeak = std::stof (p[5]);
        s.plr = std::stof (p[6]); s.corr = std::stof (p[7]); s.widthPct = std::stof (p[8]); s.dcPct = std::stof (p[9]);
        s.clips = std::stoi (p[10]); s.silencePct = std::stof (p[11]);
        std::istringstream bs (p[12]); std::string tok; int b = 0;
        while (bs >> tok && b < 8) s.band[b++] = std::stof (tok.substr (tok.find (':') + 1));
        v.push_back (i);
    }
    return v;
}
int main (int argc, char** argv)
{
    if (argc < 3) { std::cerr << "usage: advisor_cli report.txt genre-index\n"; return 2; }
    std::ifstream f (argv[1]); std::stringstream ss; ss << f.rdbuf();
    auto recs = gs::advise (parseReport (ss.str()), (gs::Genre) std::atoi (argv[2]));
    for (auto& r : recs)
        std::cout << r.track << "|" << r.code << "|" << r.prio << "|" << (int) r.kind << "|" << gs::fmt ("%.1f", r.valueDb) << "\n";
    return 0;
}
