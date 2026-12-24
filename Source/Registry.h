// Thread-sicheres Register aller GainStage-Instanzen im selben Prozess (ohne JUCE).
#pragma once
#include "Analysis.h"
#include <chrono>
#include <mutex>
#include <string>
#include <vector>

namespace gs
{
struct InstanceInfo
{
    int id = 0;
    std::string name, type;
    Snapshot snap;
    bool active = true;            // false: seit > 10 s keine Audiodaten
    double secondsSinceAudio = 0.0;
    std::chrono::steady_clock::time_point lastUpdate {};
};

class Registry
{
public:
    static Registry& get() { static Registry r; return r; }

    int add()
    {
        std::lock_guard<std::mutex> l (m);
        InstanceInfo i; i.id = nextId++; i.lastUpdate = std::chrono::steady_clock::now();
        items.push_back (i);
        return i.id;
    }
    void remove (int id)
    {
        std::lock_guard<std::mutex> l (m);
        items.erase (std::remove_if (items.begin(), items.end(), [id] (const InstanceInfo& i) { return i.id == id; }), items.end());
    }
    void setMeta (int id, const std::string& name, const std::string& type)
    {
        std::lock_guard<std::mutex> l (m);
        for (auto& i : items) if (i.id == id) { i.name = name; i.type = type; break; }
    }
    // Audio-Thread-tauglich: blockiert nie, ueberspringt bei Konflikt; keine Allokation
    void update (int id, const Snapshot& s)
    {
        std::unique_lock<std::mutex> l (m, std::try_to_lock);
        if (! l.owns_lock()) return;
        for (auto& i : items) if (i.id == id) { i.snap = s; i.lastUpdate = std::chrono::steady_clock::now(); break; }
    }
    // Kopie aller Instanzen; Instanzen ohne Audio seit inactiveSec werden als inaktiv markiert
    std::vector<InstanceInfo> all (double inactiveSec = 10.0) const
    {
        std::vector<InstanceInfo> v;
        { std::lock_guard<std::mutex> l (m); v = items; }
        const auto now = std::chrono::steady_clock::now();
        for (auto& i : v)
        {
            i.secondsSinceAudio = std::chrono::duration<double> (now - i.lastUpdate).count();
            i.active = i.secondsSinceAudio <= inactiveSec;
        }
        return v;
    }

private:
    Registry() { items.reserve (256); }
    mutable std::mutex m;
    std::vector<InstanceInfo> items;
    int nextId = 1;
};
} // namespace gs
