/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../../include/GUI/Windows/NetworkGUI.h"
#include "../../../include/Components/Components.h"
#include "../../../include/GUI/Widgets/GUIFields.h"

void NetworkGUI::DrawWinNetwork()
{
    auto *nc = Components::get()->Network();
    if (nc == nullptr) return;
    auto *session = nc->getSession();

    {
        GUIFields::Section s("SESSION");
        if (s) {
            if (session == nullptr) {
                GUIFields::Text("State", "idle");
            } else {
                const auto &cfg = session->getConfig();
                GUIFields::Text("State", "%s", Net::SessionStateName(session->getState()));
                GUIFields::Text("Transport", "%s", session->getTransport() != nullptr ? session->getTransport()->name() : "-");
                GUIFields::Text("Game", "%s v%s", cfg.gameId.c_str(), cfg.gameVersion.c_str());
                if (session->getLocalPeer() != Net::kInvalidPeer) GUIFields::Text("Local peer", "%u", session->getLocalPeer());
                GUIFields::Text("Seed", "%llu", static_cast<unsigned long long>(session->getSeed()));
                GUIFields::Text("Packet loss", "%.1f %%", session->getStats().transportLoss * 100.f);
                GUIFields::Text("Invalid packets", "%llu", static_cast<unsigned long long>(session->getStats().invalidPackets));
                if (!session->isHost() && session->getClock().isSynced())
                    GUIFields::Text("Clock offset", "%.1f ms", static_cast<double>(session->getClock().getOffsetUs()) / 1000.0);
            }
        }
    }

    {
        GUIFields::Section s("TICK");
        if (s) {
            GUIFields::Text("Fixed step", "%s", nc->isFixedStep() ? "on" : "off");
            GUIFields::Text("Tick", "%u  (%u Hz)", nc->getTick(), nc->getTickRate());
            GUIFields::Text("Alpha", "%.2f", nc->getAlpha());
            GUIFields::Text("Ticks last frame", "%d", nc->getTicksLastFrame());
            GUIFields::Text("Dropped ticks", "%llu", static_cast<unsigned long long>(nc->getDroppedTicks()));
        }
    }

    if (const auto *model = nc->getModel()) {
        GUIFields::Section s("SYNC");
        if (s) {
            GUIFields::Text("Model", "%s", model->name());
            GUIFields::Text("Status", "%s", model->status().c_str());
            if (const auto *ls = nc->getLockstep()) {
                GUIFields::Text("Input delay", "%u ticks", ls->getConfig().inputDelay);
                GUIFields::Text("Stalls", "%llu", static_cast<unsigned long long>(ls->getStalls()));
            }
            if (const auto *sa = nc->getServerAuth()) {
                const auto &st = sa->getStats();
                const uint64_t n = sa->isServerSide() ? st.snapshotsSent : st.snapshotsReceived;
                GUIFields::Text("Snapshots", "%llu  (every %u ticks)", static_cast<unsigned long long>(n), sa->getConfig().snapshotInterval);
                GUIFields::Text("Snapshot size", "%u B last in %u parts, %llu B avg", st.lastSnapshotBytes, st.lastSnapshotParts,
                                static_cast<unsigned long long>(n > 0 ? st.snapshotBytes / n : 0));
                GUIFields::Text("Entities in view", "%u", st.lastSnapshotEntities);
                if (sa->isServerSide()) {
                    GUIFields::Text("Inputs lost", "%llu", static_cast<unsigned long long>(st.inputsLost));
                    GUIFields::Text("Deferred / full resends", "%llu / %llu", static_cast<unsigned long long>(st.entitiesDeferred),
                                    static_cast<unsigned long long>(st.fullResends));
                    GUIFields::Text("Events sent", "%llu", static_cast<unsigned long long>(st.eventsSent));
                } else {
                    GUIFields::Text("Complete snapshots", "%llu / %llu", static_cast<unsigned long long>(st.snapshotsComplete),
                                    static_cast<unsigned long long>(st.snapshotsReceived));
                    GUIFields::Text("Max gap", "%.0f ms", st.maxGapMs);
                    GUIFields::Text("Reconciles", "%llu", static_cast<unsigned long long>(st.reconciles));
                    GUIFields::Text("Events received", "%llu", static_cast<unsigned long long>(st.eventsReceived));
                }
            }
            if (const auto *rb = nc->getRollback()) {
                const auto &st = rb->getStats();
                GUIFields::Text("Input delay", "%u ticks (max rollback %u)", rb->getConfig().inputDelay, rb->getConfig().maxRollback);
                GUIFields::Text("Confirmed tick", "%u", rb->getConfirmedTick());
                GUIFields::Text("Rollbacks", "%llu  (max %u ticks, %llu resimulated)", static_cast<unsigned long long>(st.rollbacks),
                                st.maxDepth, static_cast<unsigned long long>(st.resimulatedTicks));
                GUIFields::Text("Mispredictions", "%llu", static_cast<unsigned long long>(st.mispredictions));
                GUIFields::Text("Stalls", "%llu", static_cast<unsigned long long>(st.stalls));
                GUIFields::Text("Checksums OK", "%llu", static_cast<unsigned long long>(st.verified));
            }
            GUIFields::Text("Recording", "%s", nc->isRecording() ? "yes" : "no");
        }
    }

    if (session != nullptr && !session->getPeers().empty()) {
        ImGui::SeparatorText("PEERS");
        if (ImGui::BeginTable("##peers", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Id");
            ImGui::TableSetupColumn("Name");
            ImGui::TableSetupColumn("Ping");
            ImGui::TableHeadersRow();
            for (const auto &[id, p] : session->getPeers()) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::Text("%u%s", id, p.local ? " (you)" : "");
                ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(p.name.c_str());
                ImGui::TableSetColumnIndex(2);
                const float ping = session->getPingMs(id);
                if (p.local) ImGui::TextUnformatted("-");
                else if (ping < 0.f) ImGui::TextUnformatted("?");
                else ImGui::Text("%.0f ms", ping);
            }
            ImGui::EndTable();
        }
    }

    if (session != nullptr) {
        ImGui::SeparatorText("CHANNELS");
        if (ImGui::BeginTable("##channels", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Channel");
            ImGui::TableSetupColumn("kbps in");
            ImGui::TableSetupColumn("kbps out");
            ImGui::TableSetupColumn("pkts in");
            ImGui::TableSetupColumn("pkts out");
            ImGui::TableHeadersRow();
            const auto &stats = session->getStats();
            for (int c = 0; c < Net::kChannelCount; c++) {
                const auto &cs = stats.channels[c];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted(Net::ChannelName(c));
                ImGui::TableSetColumnIndex(1); ImGui::Text("%.1f", cs.kbpsIn);
                ImGui::TableSetColumnIndex(2); ImGui::Text("%.1f", cs.kbpsOut);
                ImGui::TableSetColumnIndex(3); ImGui::Text("%llu", static_cast<unsigned long long>(cs.packetsIn));
                ImGui::TableSetColumnIndex(4); ImGui::Text("%llu", static_cast<unsigned long long>(cs.packetsOut));
            }
            ImGui::EndTable();
        }
    }

    {
        GUIFields::Section s("CONDITIONER");
        if (s) {
            Net::ConditionerSettings c = nc->getConditioner();
            bool changed = false;
            changed |= GUIFields::Float("Lag", &c.lagMs, 1.f, 0.f, 2000.f, "%.0f ms", "Latency added to the round trip (half on send, half on receive)");
            changed |= GUIFields::Float("Jitter", &c.jitterMs, 1.f, 0.f, 1000.f, "%.0f ms", "Random variation of the latency; packets of one channel never overtake each other");
            changed |= GUIFields::Float("Loss", &c.lossPct, 0.1f, 0.f, 100.f, "%.1f %%", "Unreliable packets are dropped; reliable ones arrive late, as after a resend");
            if (changed) nc->setConditioner(c);
            if (const auto *layer = nc->getConditionerLayer()) {
                GUIFields::Text("Dropped", "%llu", static_cast<unsigned long long>(layer->getStats().dropped));
                GUIFields::Text("Resent", "%llu", static_cast<unsigned long long>(layer->getStats().retransmitted));
            }
        }
    }
}
