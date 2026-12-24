// Thread-sicheres Register aller GainStage-Instanzen im selben Prozess (ohne JUCE).
#pragma once
#include "Analysis.h"
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace gs
{
struct ParamState { float trimDb = 0.f, outDb = 0.f; };

// Zugriff auf die Parameter einer Instanz. Wird nur im Message-Thread aufgerufen.
struct Controls
{
    std::function<ParamState()> get;
    std::function<void (std::optional<float> trim, std::optional<float> out)> set;
    std::function<void()> resetAnalysis;   // Messung dieser Instanz zuruecksetzen (setzt nur ein Flag)
};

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
        std::lock_guard<std::recursive_mutex> l (m);
        InstanceInfo i; i.id = nextId++; i.lastUpdate = std::chrono::steady_clock::now();
        items.push_back (i);
        return i.id;
    }
    void remove (int id)
    {
        std::lock_guard<std::recursive_mutex> l (m);
        controls.erase (id);
        items.erase (std::remove_if (items.begin(), items.end(), [id] (const InstanceInfo& i) { return i.id == id; }), items.end());
    }
    void setMeta (int id, const std::string& name, const std::string& type)
    {
        std::lock_guard<std::recursive_mutex> l (m);
        for (auto& i : items) if (i.id == id) { i.name = name; i.type = type; break; }
    }
    // Parameterzugriff (Message-Thread). Der Handler wird unter dem Registry-Lock aufgerufen,
    // remove() wartet daher auf laufende Zugriffe -> kein Zugriff auf zerstoerte Instanzen.
    void setControls (int id, Controls c) { std::lock_guard<std::recursive_mutex> l (m); controls[id] = std::move (c); }
    bool getParams (int id, ParamState& out) const
    {
        std::lock_guard<std::recursive_mutex> l (m);
        auto it = controls.find (id);
        if (it == controls.end() || ! it->second.get) return false;
        out = it->second.get();
        return true;
    }
    bool setParams (int id, std::optional<float> trim, std::optional<float> outDb)
    {
        std::lock_guard<std::recursive_mutex> l (m);
        auto it = controls.find (id);
        if (it == controls.end() || ! it->second.set) return false;
        it->second.set (trim, outDb);
        return true;
    }

    void resetAllAnalyses()
    {
        std::lock_guard<std::recursive_mutex> l (m);
        for (auto& kv : controls) if (kv.second.resetAnalysis) kv.second.resetAnalysis();
    }
    bool snapshotOf (int id, Snapshot& out) const
    {
        std::lock_guard<std::recursive_mutex> l (m);
        for (auto& i : items) if (i.id == id) { out = i.snap; return true; }
        return false;
    }

    // Audio-Thread-tauglich: blockiert nie, ueberspringt bei Konflikt; keine Allokation
    void update (int id, const Snapshot& s)
    {
        std::unique_lock<std::recursive_mutex> l (m, std::try_to_lock);
        if (! l.owns_lock()) return;
        for (auto& i : items) if (i.id == id) { i.snap = s; i.lastUpdate = std::chrono::steady_clock::now(); break; }
    }
    // Kopie aller Instanzen; Instanzen ohne Audio seit inactiveSec werden als inaktiv markiert
    std::vector<InstanceInfo> all (double inactiveSec = 10.0) const
    {
        std::vector<InstanceInfo> v;
        { std::lock_guard<std::recursive_mutex> l (m); v = items; }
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
    mutable std::recursive_mutex m;
    std::vector<InstanceInfo> items;
    std::map<int, Controls> controls;
    int nextId = 1;
};
} // namespace gs
