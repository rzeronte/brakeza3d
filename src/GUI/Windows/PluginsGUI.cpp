/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../../include/GUI/Windows/PluginsGUI.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <string>
#include <unordered_map>
#include <imgui.h>

#include "../../../include/LUA/PluginManager.h"
#include "../../../include/GUI/Widgets/GUIFields.h"

namespace {
    using Plugin = PluginManager::Plugin;
    using Status = PluginManager::Status;

    constexpr ImVec4 COLOR_OK      = ImVec4(0.0f, 1.0f, 0.0f, 1.0f);
    constexpr ImVec4 COLOR_IDLE    = ImVec4(0.5f, 0.5f, 0.5f, 1.0f);
    constexpr ImVec4 COLOR_PENDING = ImVec4(1.0f, 1.0f, 0.0f, 1.0f);
    constexpr ImVec4 COLOR_WARN    = ImVec4(1.0f, 0.5f, 0.0f, 1.0f);
    constexpr ImVec4 COLOR_ERROR   = ImVec4(1.0f, 0.3f, 0.3f, 1.0f);
    constexpr ImVec4 COLOR_TITLE   = ImVec4(0.4f, 0.8f, 1.0f, 1.0f);

    constexpr int    HISTORY = 120;
    constexpr double RESCAN_SECONDS = 2.0;   // la carpeta se relee sola: detecta DLL nuevas y recompiladas

    // Coste por frame: los plugins dan llamadas y ms acumulados; aqui se restan entre frames
    struct CounterCost {
        uint64_t lastCalls = 0;
        double   lastMs = 0.0;
        double   msFrame = 0.0;      // media movil
        double   callsFrame = 0.0;
        bool     init = false;
    };
    struct PluginCost {
        int    lastFrame = -1;
        float  history[HISTORY] = {};
        int    offset = 0;
        double msFrame = 0.0;        // media movil del total
        bool   sampled = false;
        std::vector<PluginManager::Counter> counters;
        std::unordered_map<std::string, CounterCost> perCounter;
    };

    std::unordered_map<std::string, PluginCost> costs;
    int    selected = 0;
    double lastRescan = -1.0;
    char   exportFilter[64] = "";

    // Punto de color (el "●" no esta en la fuente del editor)
    void Dot(const ImVec4 &color)
    {
        const float h = ImGui::GetTextLineHeight();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(pos.x + h * 0.5f, pos.y + h * 0.5f), h * 0.3f, ImGui::GetColorU32(color));
        ImGui::Dummy(ImVec2(h, h));
        ImGui::SameLine(0, 4);
    }

    ImVec4 StatusColor(const Plugin &p)
    {
        if (p.missingOnDisk) return COLOR_ERROR;
        if (p.changedOnDisk()) return COLOR_WARN;
        switch (p.status) {
            case Status::Loaded:    return COLOR_OK;
            case Status::Disabled:  return COLOR_IDLE;
            case Status::NotLoaded: return COLOR_PENDING;
            default:                return COLOR_ERROR;
        }
    }

    std::string StatusText(const Plugin &p)
    {
        if (p.missingOnDisk) return std::string(PluginManager::StatusName(p.status)) + " (file deleted)";
        if (p.changedOnDisk()) return "Loaded (rebuilt on disk)";
        return PluginManager::StatusName(p.status);
    }

    std::string FormatSize(uintmax_t bytes)
    {
        char buf[32];
        if (bytes >= 1024 * 1024) snprintf(buf, sizeof(buf), "%.2f MB", (double) bytes / (1024.0 * 1024.0));
        else if (bytes >= 1024)   snprintf(buf, sizeof(buf), "%.1f KB", (double) bytes / 1024.0);
        else                      snprintf(buf, sizeof(buf), "%llu B", (unsigned long long) bytes);
        return buf;
    }

    std::string FormatTime(std::time_t t)
    {
        if (t == 0) return "-";
        char buf[32];
        std::tm tm{};
#if defined(_WIN32)
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
        return buf;
    }

    bool CanLoadNow(const Plugin &p)
    {
        // RegisterError queda fuera: pudo registrar algo a medias y su DLL sigue cargada
        return !p.missingOnDisk && (p.status == Status::NotLoaded || p.status == Status::Disabled ||
                                    p.status == Status::LoadFailed || p.status == Status::NotAPlugin ||
                                    p.status == Status::ApiMismatch);
    }

    void Sample(const Plugin &p)
    {
        if (!p.isLoaded() || !p.hasCounters) return;
        auto &c = costs[p.file];
        const int frame = ImGui::GetFrameCount();
        if (c.lastFrame == frame) return;
        const int frames = c.lastFrame < 0 ? 1 : std::max(1, frame - c.lastFrame);
        const bool first = c.lastFrame < 0;
        c.lastFrame = frame;

        c.counters = PluginManager::ReadCounters(p);
        double total = 0.0;
        for (const auto &k : c.counters) {
            auto &cc = c.perCounter[k.name];
            if (cc.init && k.ms >= cc.lastMs && k.calls >= cc.lastCalls) {
                const double ms = (k.ms - cc.lastMs) / frames;
                const double calls = (double) (k.calls - cc.lastCalls) / frames;
                cc.msFrame += (ms - cc.msFrame) * 0.1;
                cc.callsFrame += (calls - cc.callsFrame) * 0.1;
                total += ms;
            }
            cc.lastMs = k.ms;
            cc.lastCalls = k.calls;
            cc.init = true;
        }
        if (!first) {
            c.history[c.offset] = (float) total;
            c.offset = (c.offset + 1) % HISTORY;
            c.msFrame = c.sampled ? c.msFrame + (total - c.msFrame) * 0.1 : total;
            c.sampled = true;
        }
    }

    void CopyLines(const std::vector<std::string> &lines)
    {
        std::string text;
        for (const auto &l : lines) text += l + "\n";
        ImGui::SetClipboardText(text.c_str());
    }

    void DrawActions(Plugin &p)
    {
        if (CanLoadNow(p)) {
            const bool failed = p.status == Status::LoadFailed || p.status == Status::NotAPlugin || p.status == Status::ApiMismatch;
            if (ImGui::Button(failed ? "Retry" : "Load now", ImVec2(110, 0))) {
                PluginManager::LoadNow(p);
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Load the DLL and register it in the running Lua interpreter.\n"
                                  "Scripts that already ran will not see it until they are reloaded.");
            ImGui::SameLine();
        }
        if (ImGui::Button("Show in folder", ImVec2(130, 0))) PluginManager::ShowInFolder(p);
        ImGui::SameLine();
        if (ImGui::Button("Copy path", ImVec2(100, 0))) {
            ImGui::SetClipboardText((p.absolutePath.empty() ? p.file : p.absolutePath).c_str());
        }
    }

    void DrawInfo(Plugin &p)
    {
        {
            GUIFields::Section s("PLUGIN");
            if (s) {
                if (p.hasInfo) {
                    GUIFields::Text("Name", "%s", p.displayName.empty() ? p.name.c_str() : p.displayName.c_str());
                    GUIFields::Text("Version", "%s", p.version.empty() ? "-" : p.version.c_str());
                    GUIFields::Text("Author", "%s", p.author.empty() ? "-" : p.author.c_str());
                    if (!p.description.empty()) {
                        GUIFields::Row("Description");
                        ImGui::TextWrapped("%s", p.description.c_str());
                    }
                } else {
                    GUIFields::Text("Name", "%s", p.name.c_str());
                    GUIFields::Row("Metadata", "Add BZ_PLUGIN_INFO(name, version, author, description) to the plugin source.");
                    ImGui::TextDisabled("not provided (BZ_PLUGIN_INFO)");
                }
            }
        }
        {
            GUIFields::Section s("STATUS");
            if (s) {
                GUIFields::Row("Status");
                ImGui::TextColored(StatusColor(p), "%s", StatusText(p).c_str());
                if (p.changedOnDisk()) {
                    GUIFields::Row("Note");
                    ImGui::TextColored(COLOR_WARN, "Rebuilt on disk: restart the engine to use it");
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("A loaded plugin can't be swapped while the engine runs:\n"
                                          "its Lua types point at the code of the loaded DLL.");
                }
                if (!p.error.empty()) {
                    GUIFields::Row("Error");
                    ImGui::PushStyleColor(ImGuiCol_Text, COLOR_ERROR);
                    ImGui::TextWrapped("%s", p.error.c_str());
                    ImGui::PopStyleColor();
                }
                bool atStartup = p.enabledAtStartup;
                if (GUIFields::Check("Load at startup", &atStartup,
                                     "Saved in plugins/plugins.json. Turning it off takes effect on the next start\n"
                                     "(a loaded plugin is never unloaded while the engine runs).")) {
                    PluginManager::SetEnabledAtStartup(p, atStartup);
                }
                if (p.apiVersion >= 0) GUIFields::Text("Plugin API", "v%d  (engine v%d)", p.apiVersion, PluginManager::API_VERSION);
                else                   GUIFields::Text("Plugin API", "-  (engine v%d)", PluginManager::API_VERSION);
                if (p.isLoaded()) {
                    GUIFields::Text("Loaded at", "%s", FormatTime(p.loadedAt).c_str());
                    GUIFields::Text("Load time", "%.2f ms  (register %.2f ms)", p.loadMs, p.registerMs);
                }
            }
        }
        {
            GUIFields::Section s("FILE");
            if (s) {
                GUIFields::Text("Path", "%s", p.file.c_str());
                if (!p.absolutePath.empty()) {
                    GUIFields::Row("Absolute");
                    ImGui::TextWrapped("%s", p.absolutePath.c_str());
                }
                GUIFields::Text("Size", "%s", FormatSize(p.fileSize).c_str());
                GUIFields::Text("Modified", "%s", FormatTime(p.fileTimeNow).c_str());
                if (p.linkTime != 0) GUIFields::Text("Linked", "%s", FormatTime(p.linkTime).c_str());
            }
        }
        if (p.imageBase != 0) {
            GUIFields::Section s("MODULE");
            if (s) {
                GUIFields::Text("Base address", "0x%llx", (unsigned long long) p.imageBase);
                if (p.imageSize != 0) GUIFields::Text("Image size", "%s", FormatSize(p.imageSize).c_str());
                GUIFields::Text("Exports", "%zu", p.exports.size());
                GUIFields::Text("Dependencies", "%zu", p.imports.size());
                GUIFields::Text("Lua globals", "%zu", p.luaGlobals.size());
                GUIFields::Text("Cost counters", "%s", p.hasCounters ? "yes" : "no");
            }
        }
        ImGui::Spacing();
        DrawActions(p);
    }

    void DrawLua(const Plugin &p)
    {
        if (!p.isLoaded()) {
            ImGui::TextDisabled("Not registered in Lua.");
            return;
        }
        if (p.luaGlobals.empty()) {
            ImGui::TextDisabled("No new globals (it may extend existing tables).");
            return;
        }
        ImGui::TextDisabled("Globals created by bz_plugin_register:");
        if (ImGui::BeginTable("##lua", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY,
                              ImVec2(0, std::min(300.0f, 26.0f + 22.0f * (float) p.luaGlobals.size())))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 90);
            ImGui::TableHeadersRow();
            for (const auto &g : p.luaGlobals) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(g.name.c_str());
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", g.type.c_str());
            }
            ImGui::EndTable();
        }
        if (ImGui::Button("Copy names", ImVec2(110, 0))) {
            std::vector<std::string> names;
            for (const auto &g : p.luaGlobals) names.push_back(g.name);
            CopyLines(names);
        }
    }

    void DrawList(const char *id, const std::vector<std::string> &items, bool filtered, const char *empty)
    {
        if (items.empty()) {
            ImGui::TextDisabled("%s", empty);
            return;
        }
        std::vector<const std::string *> shown;
        if (filtered) {
            ImGui::SetNextItemWidth(220);
            ImGui::InputTextWithHint("##filter", "Filter...", exportFilter, sizeof(exportFilter));
            ImGui::SameLine();
        }
        std::string needle = filtered ? exportFilter : "";
        std::transform(needle.begin(), needle.end(), needle.begin(), ::tolower);
        for (const auto &s : items) {
            if (!needle.empty()) {
                std::string low = s;
                std::transform(low.begin(), low.end(), low.begin(), ::tolower);
                if (low.find(needle) == std::string::npos) continue;
            }
            shown.push_back(&s);
        }
        if (ImGui::Button("Copy", ImVec2(70, 0))) {
            std::vector<std::string> lines;
            for (auto *s : shown) lines.push_back(*s);
            CopyLines(lines);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%zu / %zu", shown.size(), items.size());

        if (ImGui::BeginChild(id, ImVec2(0, 0), true)) {
            ImGuiListClipper clipper;
            clipper.Begin((int) shown.size());
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                    const bool own = shown[i]->rfind("bz_plugin_", 0) == 0;
                    if (own) ImGui::TextColored(COLOR_TITLE, "%s", shown[i]->c_str());
                    else     ImGui::TextUnformatted(shown[i]->c_str());
                }
            }
        }
        ImGui::EndChild();
    }

    void DrawCost(const Plugin &p)
    {
        if (!p.isLoaded()) {
            ImGui::TextDisabled("Not loaded.");
            return;
        }
        if (!p.hasCounters) {
            ImGui::TextDisabled("This plugin does not report its cost.");
            ImGui::TextDisabled("Export bz_plugin_counters (see include/LUA/BrakezaPlugin.h) to see it here.");
            return;
        }
        auto &c = costs[p.file];
        ImGui::Text("Total: %.3f ms/frame", c.msFrame);
        ImGui::TextDisabled("ms/frame (last %d frames):", HISTORY);
        float maxV = 0.1f;
        for (float v : c.history) maxV = std::max(maxV, v);
        ImGui::PlotLines("##cost", c.history, HISTORY, c.offset, nullptr, 0.0f, maxV * 1.1f, ImVec2(-1, 50));

        if (p.canResetCounters) {
            if (ImGui::Button("Reset counters", ImVec2(130, 0))) {
                PluginManager::ResetCounters(p);
                c.perCounter.clear();
            }
            ImGui::SameLine();
        }
        ImGui::TextDisabled("%zu counters", c.counters.size());

        const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_Sortable | ImGuiTableFlags_SizingFixedFit;
        if (ImGui::BeginTable("##counters", 6, flags, ImVec2(0, 0))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_NoSort, 30);
            ImGui::TableSetupColumn("Counter", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("ms/frame", ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_PreferSortDescending, 75);
            ImGui::TableSetupColumn("calls/frame", ImGuiTableColumnFlags_PreferSortDescending, 80);
            ImGui::TableSetupColumn("Calls", ImGuiTableColumnFlags_PreferSortDescending, 90);
            ImGui::TableSetupColumn("Total ms", ImGuiTableColumnFlags_PreferSortDescending, 85);
            ImGui::TableHeadersRow();

            std::vector<int> order(c.counters.size());
            for (size_t i = 0; i < order.size(); i++) order[i] = (int) i;
            if (const ImGuiTableSortSpecs *specs = ImGui::TableGetSortSpecs(); specs != nullptr && specs->SpecsCount > 0) {
                const int col = specs->Specs[0].ColumnIndex;
                const bool asc = specs->Specs[0].SortDirection == ImGuiSortDirection_Ascending;
                auto key = [&](int i) -> double {
                    const auto &k = c.counters[i];
                    const auto &cc = c.perCounter[k.name];
                    switch (col) {
                        case 2: return cc.msFrame;
                        case 3: return cc.callsFrame;
                        case 4: return (double) k.calls;
                        case 5: return k.ms;
                        default: return 0.0;
                    }
                };
                std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
                    if (col == 1) return asc ? c.counters[a].name < c.counters[b].name : c.counters[a].name > c.counters[b].name;
                    return asc ? key(a) < key(b) : key(a) > key(b);
                });
            }

            for (int i : order) {
                const auto &k = c.counters[i];
                const auto &cc = c.perCounter[k.name];
                ImGui::TableNextRow();
                ImGui::PushID(k.name.c_str());
                ImGui::TableNextColumn();
                if (k.enabled >= 0) {
                    bool on = k.enabled != 0;
                    if (!p.canToggleCounters) ImGui::BeginDisabled();
                    if (ImGui::Checkbox("##on", &on)) PluginManager::SetCounterEnabled(p, k.name, on);
                    if (!p.canToggleCounters) ImGui::EndDisabled();
                }
                ImGui::TableNextColumn();
                if (k.enabled == 0) ImGui::TextDisabled("%s", k.name.c_str());
                else                ImGui::TextUnformatted(k.name.c_str());
                ImGui::TableNextColumn();
                ImGui::TextColored(cc.msFrame >= 1.0 ? COLOR_ERROR : cc.msFrame >= 0.25 ? COLOR_PENDING : ImGui::GetStyleColorVec4(ImGuiCol_Text),
                                   "%.3f", cc.msFrame);
                ImGui::TableNextColumn();
                ImGui::Text("%.1f", cc.callsFrame);
                ImGui::TableNextColumn();
                ImGui::Text("%llu", (unsigned long long) k.calls);
                ImGui::TableNextColumn();
                ImGui::Text("%.1f", k.ms);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
}

void PluginsGUI::DrawWinPlugins()
{
    auto &plugins = PluginManager::GetPlugins();

    const double now = ImGui::GetTime();
    if (lastRescan < 0.0 || now - lastRescan > RESCAN_SECONDS) {
        PluginManager::Rescan();
        lastRescan = now;
    }
    for (const auto &p : plugins) Sample(p);

    // ── Resumen ───────────────────────────────────────────────────────────────
    int loaded = 0, failed = 0, pending = 0, rebuilt = 0;
    for (const auto &p : plugins) {
        if (p.isLoaded()) loaded++;
        if (p.status == Status::NotLoaded) pending++;
        if (p.changedOnDisk()) rebuilt++;
        if (p.status == Status::LoadFailed || p.status == Status::NotAPlugin ||
            p.status == Status::ApiMismatch || p.status == Status::RegisterError) failed++;
    }

    ImGui::TextColored(COLOR_TITLE, "Plugins");
    ImGui::SameLine(0, 12);
    if (PluginManager::GetFolder().empty()) {
        Dot(COLOR_IDLE);
        ImGui::TextColored(COLOR_IDLE, "no %s folder", PluginManager::PLUGINS_DIR);
    } else {
        Dot(failed > 0 ? COLOR_ERROR : loaded > 0 ? COLOR_OK : COLOR_IDLE);
        ImGui::TextColored(loaded > 0 ? COLOR_OK : COLOR_IDLE, "%d loaded", loaded);
        if (failed > 0)  { ImGui::SameLine(); ImGui::TextColored(COLOR_ERROR, "· %d failed", failed); }
        if (pending > 0) { ImGui::SameLine(); ImGui::TextColored(COLOR_PENDING, "· %d new", pending); }
        if (rebuilt > 0) { ImGui::SameLine(); ImGui::TextColored(COLOR_WARN, "· %d rebuilt (restart)", rebuilt); }
        ImGui::SameLine();
        ImGui::TextDisabled("· API v%d · %s", PluginManager::API_VERSION, PluginManager::GetFolder().c_str());
    }
    ImGui::Separator();

    if (ImGui::Button("Rescan", ImVec2(90, 0))) {
        PluginManager::Rescan();
        lastRescan = now;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Re-read the folder (it also refreshes on its own every %.0f s).", RESCAN_SECONDS);
    ImGui::SameLine();
    if (ImGui::Button("Open folder", ImVec2(110, 0))) PluginManager::OpenFolder();
    ImGui::SameLine();
    if (pending == 0) ImGui::BeginDisabled();
    char loadLabel[48];
    snprintf(loadLabel, sizeof(loadLabel), "Load new (%d)", pending);
    if (ImGui::Button(loadLabel, ImVec2(120, 0))) {
        for (auto &p : plugins) {
            if (p.status == Status::NotLoaded) PluginManager::LoadNow(p);
        }
    }
    if (pending == 0) ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Load the DLLs that appeared in the folder after the engine started.");
    ImGui::Spacing();

    if (plugins.empty()) {
        ImGui::TextDisabled("No plugins. Build one with plugins/build_plugin.ps1 (see plugins/example).");
        return;
    }

    // ── Lista ─────────────────────────────────────────────────────────────────
    selected = std::clamp(selected, 0, (int) plugins.size() - 1);
    const float rowHeight = ImGui::GetTextLineHeight() + ImGui::GetStyle().CellPadding.y * 2.0f;
    const float listHeight = std::min(240.0f, rowHeight * (float) (plugins.size() + 1) + 6.0f);
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit;
    if (ImGui::BeginTable("##plugins", 7, flags, ImVec2(0, listHeight))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Plugin", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Version", 0, 60);
        ImGui::TableSetupColumn("Status", 0, 150);
        ImGui::TableSetupColumn("Size", 0, 70);
        ImGui::TableSetupColumn("Modified", 0, 130);
        ImGui::TableSetupColumn("Lua", 0, 35);
        ImGui::TableSetupColumn("ms/frame", 0, 65);
        ImGui::TableHeadersRow();

        for (int i = 0; i < (int) plugins.size(); i++) {
            auto &p = plugins[i];
            ImGui::TableNextRow();
            ImGui::PushID(i);
            ImGui::TableNextColumn();
            if (ImGui::Selectable("##row", selected == i, ImGuiSelectableFlags_SpanAllColumns)) selected = i;
            ImGui::SameLine();
            Dot(StatusColor(p));
            ImGui::TextUnformatted(p.hasInfo && !p.displayName.empty() ? p.displayName.c_str() : p.name.c_str());
            if (ImGui::IsItemHovered() && !p.description.empty()) ImGui::SetTooltip("%s", p.description.c_str());
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", p.version.empty() ? "-" : p.version.c_str());
            ImGui::TableNextColumn();
            ImGui::TextColored(StatusColor(p), "%s", StatusText(p).c_str());
            if (ImGui::IsItemHovered() && !p.error.empty()) ImGui::SetTooltip("%s", p.error.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(FormatSize(p.fileSize).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(FormatTime(p.fileTimeNow).c_str());
            ImGui::TableNextColumn();
            if (p.isLoaded()) ImGui::Text("%zu", p.luaGlobals.size());
            else              ImGui::TextDisabled("-");
            ImGui::TableNextColumn();
            if (p.isLoaded() && p.hasCounters) ImGui::Text("%.3f", costs[p.file].msFrame);
            else                               ImGui::TextDisabled("n/a");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::Spacing();

    // ── Detalle ───────────────────────────────────────────────────────────────
    auto &p = plugins[selected];
    ImGui::TextColored(COLOR_TITLE, "%s", p.name.c_str());
    ImGui::SameLine(0, 12);
    Dot(StatusColor(p));
    ImGui::TextColored(StatusColor(p), "%s", StatusText(p).c_str());
    ImGui::Separator();

    if (ImGui::BeginTabBar("##pluginTabs")) {
        if (ImGui::BeginTabItem("Info")) {
            if (ImGui::BeginChild("##info")) DrawInfo(p);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        char label[48];
        snprintf(label, sizeof(label), "Lua (%zu)###lua", p.luaGlobals.size());
        if (ImGui::BeginTabItem(label)) {
            DrawLua(p);
            ImGui::EndTabItem();
        }
        snprintf(label, sizeof(label), "Exports (%zu)###exports", p.exports.size());
        if (ImGui::BeginTabItem(label)) {
            DrawList("##exports", p.exports, true, p.imageBase != 0 ? "No exports." : "Module not loaded.");
            ImGui::EndTabItem();
        }
        snprintf(label, sizeof(label), "Dependencies (%zu)###deps", p.imports.size());
        if (ImGui::BeginTabItem(label)) {
            DrawList("##deps", p.imports, false, p.imageBase != 0 ? "No dependencies." : "Module not loaded.");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Cost")) {
            DrawCost(p);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}
