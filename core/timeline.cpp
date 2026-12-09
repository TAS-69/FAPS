#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "timeline.h"

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

namespace faps {
using namespace DirectX;

void Timeline::load(std::shared_ptr<const Pack> pack) {
    pack_ = std::move(pack);
    duration_ = pack_ ? pack_->duration() : 0.;
    playing_ = finished_ = pending_ = started_ = false;
    time_ = done_ = looped_ = 0.;
    lapped_ = false;
    laps_ = 0;
    inSection_ = 0.;
    queued_.clear();
    section_ = sectionAt(0.);
}

int Timeline::sectionAt(double seconds) const {
    if (!pack_ || pack_->sections.empty()) return -1;
    for (std::size_t i = 0; i < pack_->sections.size(); ++i)
        if (seconds < pack_->sections[i].end) return static_cast<int>(i);
    return static_cast<int>(pack_->sections.size()) - 1;
}

void Timeline::seek(double seconds) {
    time_ = done_ = std::clamp(std::isfinite(seconds) ? seconds : 0., 0., duration_);
    section_ = sectionAt(time_);
    pending_ = finished_ = false;
    started_ = false;
    lapped_ = false;
    laps_ = 0;
    inSection_ = 0.;
    queued_.clear();
}

const Section* Timeline::waitingFor() const {
    if (!pack_ || section_ < 0 || finished_) return nullptr;
    const auto& section = pack_->sections[section_];
    return section.mode == Section::Mode::once ? nullptr : &section;
}

bool Timeline::waiting() const { return waitingFor() && !pending_; }

Lap Timeline::lap() const {
    if (!pack_ || section_ < 0 || finished_) return {};
    const auto& section = pack_->sections[static_cast<std::size_t>(section_)];
    if (section.mode != Section::Mode::loop) return {};
    return {section.start, section.end, lapped_, !pending_};
}

double Timeline::rate() const {
    double tempo = pack_ && pack_->tempo != 1.f ? std::clamp(static_cast<double>(pack_->tempo), .05, 10.) : 1.;
    if (rate_ != 1.) tempo *= rate_;
    if (!pack_ || section_ < 0) return tempo;
    const auto& section = pack_->sections[static_cast<std::size_t>(section_)];
    const double span = section.end - section.start;
    const double speed = section.speedAt(span > 1e-6 ? static_cast<float>((time_ - section.start) / span) : 0.f);
    return tempo == 1. ? speed : speed * tempo;
}

void Timeline::trigger() {
    const auto* section = waitingFor();
    if (!section || pending_) return;
    pending_ = true;
    for (const auto& event : pack_->events)
        if (event.section == section_) queued_.push_back(&event);
}

void Timeline::collect(double from, double to, std::vector<const Event*>& out) const {
    const auto first = out.size();
    for (const auto& event : pack_->events)
        if (event.section < 0 && event.time >= from && event.time < to) out.push_back(&event);
    std::stable_sort(out.begin() + static_cast<std::ptrdiff_t>(first), out.end(),
                     [](const Event* a, const Event* b) { return a->time < b->time; });
}

Timeline::Step Timeline::advance(double seconds) {
    Step step;
    // A stage waiting for Next stage moves on by itself after so long, when the pack's kind says so. A stage whose button
    // lets the time round play out (SexLab's) is pressed during its last time round, so it goes round just so many times.
    if (pack_ && playing_ && !finished_ && waiting()) {
        inSection_ += std::clamp(std::isfinite(seconds) ? seconds : 0., 0., .5);
        const int laps = pack_->advanceLaps - (waitingFor()->finish ? 1 : 0);
        if ((pack_->advanceSeconds > 0.f && inSection_ >= pack_->advanceSeconds) || (pack_->advanceLaps > 0 && laps_ >= laps))
            trigger();
    }
    step.fired.swap(queued_);
    if (!pack_ || !playing_ || finished_ || duration_ <= 0.) return step;
    double left = std::clamp(std::isfinite(seconds) ? seconds : 0., 0., .5);
    // Outside stages the clock runs at the pack's tempo alone (and the rate set from outside).
    double tempo = pack_->tempo != 1.f ? std::clamp(static_cast<double>(pack_->tempo), .05, 10.) : 1.;
    if (rate_ != 1.) tempo *= rate_;
    const auto reach = [&](double to) {
        if (to <= done_) return;
        collect(done_, to, step.fired);
        done_ = to;
    };
    // A frame can cross several short sections, but never loop without moving.
    for (int guard = 0; guard < 64; ++guard) {
        started_ = true;
        if (section_ < 0) {
            const double to = (std::min)(time_ + left * tempo, duration_);
            reach(to);
            left -= tempo == 1. ? to - time_ : (to - time_) / tempo;
            time_ = to;
            if (time_ < duration_ || left <= 0.) break;
        } else {
            const auto& section = pack_->sections[section_];
            const bool stays = section.mode != Section::Mode::once && !pending_;
            if (pending_ && !section.finish) {
                // The button moves on at once.
                pending_ = false;
                step.jumped = true;
                time_ = done_ = section.end;
            } else {
                // Within a stage the clock runs at the stage's speed: a real second plays `rate` seconds of the scene.
                const double r = rate();
                const double to = (std::min)(time_ + left * r, double(section.end));
                reach(to);
                left -= (to - time_) / r;
                time_ = to;
                if (time_ < section.end) break;
                if (stays && section.mode == Section::Mode::loop) {
                    looped_ += time_ - section.start;
                    lapped_ = true;
                    ++laps_;
                    time_ = done_ = section.start;
                    step.wrapped = true;
                    if (left <= 0.) break;
                    continue;
                }
                if (stays) {
                    // A hold keeps its last moment.
                    break;
                }
                pending_ = false;
            }
            if (section_ + 1 < static_cast<int>(pack_->sections.size())) {
                ++section_;
                lapped_ = false;
                laps_ = 0;
                inSection_ = 0.;
                if (left <= 0.) break;
                continue;
            }
            // After the last section the timeline plays out to its end.
            const double to = (std::min)(time_ + left * tempo, duration_);
            reach(to);
            left -= tempo == 1. ? to - time_ : (to - time_) / tempo;
            time_ = to;
            if (time_ < duration_) break;
        }
        if (pack_->repeat) {
            time_ = done_ = 0.;
            section_ = sectionAt(0.);
            lapped_ = false;
            laps_ = 0;
            inSection_ = 0.;
            pending_ = false;
            step.wrapped = true;
            if (left <= 0.) break;
            continue;
        }
        collect(duration_, duration_ + 1e-3, step.fired);  // Events exactly at the end.
        finished_ = true;
        playing_ = false;
        break;
    }
    return step;
}

void Timeline::follow(double seconds) {
    if (!pack_ || !playing_ || finished_) return;
    double low = 0., high = duration_;
    if (section_ >= 0) {
        low = pack_->sections[section_].start;
        high = pack_->sections[section_].end;
    }
    // Only ever a nudge: a lead sound that is somewhere else entirely is not leading this moment.
    if (seconds <= low || seconds >= high || std::abs(seconds - time_) > .2) return;
    time_ = seconds;
}

std::vector<const Event*> Timeline::stateAt(double seconds) const {
    std::vector<const Event*> result;
    if (!pack_) return result;
    std::vector<const Event*> before;
    collect(0., seconds, before);
    for (const auto* event : before) {
        const auto same = std::find_if(result.begin(), result.end(), [&](const Event* other) {
            return other->role == event->role && other->action == event->action && other->extra == event->extra;
        });
        if (same == result.end()) result.push_back(event);
        else *same = event;
    }
    return result;
}

namespace {
float ease(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
}

std::vector<RoleLayer> roleAt(const Pack& pack, int role, double seconds,
                              const std::function<const Motion*(const std::string&)>& motion, const Lap* lap) {
    std::vector<RoleLayer> layers;
    const float now = static_cast<float>(seconds), finish = pack.duration();
    const auto at = [&](const Clip& clip, float moment) {
        const auto* source = motion(clip.motion);
        const float length = source ? source->duration() : 0.f;
        const float t = clip.in + (moment - clip.start) * clip.speed;
        return clip.loop && length > 1e-3f ? std::fmod(t, length) : (std::min)(t, length);
    };
    const auto end = [](const Clip& clip) { return clip.start + clip.length; };
    const auto overlays = [&](const Clip& clip) {
        const auto* source = motion(clip.motion);
        return source && source->overlays();
    };
    // Overlays (a hand pose, a head turn) lie over the clips under them, which play as if they were not there; with
    // nothing under them at this moment they play as whole bodies, as any clip.
    std::vector<RoleLayer> over;
    for (const auto& clip : pack.clips) {
        if (clip.role != role || now < clip.start || now > end(clip) || (now == end(clip) && now < finish)) continue;
        if (!motion(clip.motion)) continue;
        (overlays(clip) ? over : layers).push_back({&clip, at(clip, now), 1.f, overlays(clip)});
    }
    // In a hairline gap between clips that meet - stage times kept to four decimals, so one clip ends at 1.6666 and the
    // next starts at 1.6667 - the nearer clip holds its edge frame. With none, the character was drawn in the game's own
    // pose for that frame: a one-frame pop at stage changes and at a pack's last moment.
    if (layers.empty() && over.empty()) {
        constexpr float hairline = .02f;  // as clips that meet are told (neighbour, below)
        const Clip* nearest = nullptr;
        float gap = hairline;
        for (const auto& clip : pack.clips) {
            if (clip.role != role || !motion(clip.motion) || overlays(clip)) continue;
            const float off = now < clip.start ? clip.start - now : now - end(clip);
            if (off >= 0.f && off <= gap) {
                gap = off;
                nearest = &clip;
            }
        }
        if (nearest) layers.push_back({nearest, at(*nearest, std::clamp(now, nearest->start, end(*nearest))), 1.f, false});
    }
    if (layers.empty()) {
        layers.swap(over);
        for (auto& layer : layers) layer.overlay = false;
    }
    if (layers.empty()) return layers;
    const bool underOverlay = overlays(*layers[0].clip);
    // The clip this one follows or leads without a gap, if any, of its own kind.
    const auto neighbour = [&](const Clip& clip, bool before) -> const Clip* {
        for (const auto& other : pack.clips)
            if (&other != &clip && other.role == role && motion(other.motion) && overlays(other) == underOverlay &&
                (before ? other.start < clip.start && end(other) >= clip.start - .02f
                        : other.start > clip.start && other.start <= end(clip) + .02f)) return &other;
        return nullptr;
    };
    // Each overlay fades in and out over its own blends.
    const auto withOverlays = [&]() {
        for (auto& layer : over) {
            const auto& clip = *layer.clip;
            if (clip.blendIn > 0.f) layer.weight = (std::min)(layer.weight, ease((now - clip.start) / clip.blendIn));
            if (clip.blendOut > 0.f && !(pack.repeat && end(clip) >= finish))
                layer.weight = (std::min)(layer.weight, ease((end(clip) - now) / clip.blendOut));
            if (layer.weight > 0.f) layers.push_back(layer);
        }
        return layers;
    };
    std::stable_sort(layers.begin(), layers.end(), [](const RoleLayer& a, const RoleLayer& b) { return a.clip->start < b.clip->start; });
    if (layers.size() > 2) layers.erase(layers.begin(), layers.end() - 2);
    if (layers.size() == 2) {
        // Overlapping clips cross-fade over their overlap.
        const float overlap = end(*layers[0].clip) - layers[1].clip->start;
        const float share = overlap > 1e-3f ? ease((now - layers[1].clip->start) / overlap) : 1.f;
        layers[0].weight = 1.f - share;
        layers[1].weight = share;
        return withOverlays();
    }
    auto& only = layers[0];
    const auto& clip = *only.clip;
    const auto* previous = neighbour(clip, true);
    const auto* next = neighbour(clip, false);
    // A stage that has gone round carries on from its own end at its start, and one that goes round again keeps hold
    // of the body at its end: no easing to the game's pose, or from the stage before, at every lap.
    const bool fromItself = lap && lap->lapped && std::abs(clip.start - lap->start) < .02f;
    const bool intoItself = lap && lap->wraps && std::abs(end(clip) - lap->end) < .02f;
    // The body eases in from the game and back to it, but never between clips that meet.
    if (!previous && !fromItself && clip.blendIn > 0.f) only.weight = (std::min)(only.weight, ease((now - clip.start) / clip.blendIn));
    if (!next && !intoItself && clip.blendOut > 0.f && !(pack.repeat && end(clip) >= finish))
        only.weight = (std::min)(only.weight, ease((end(clip) - now) / clip.blendOut));
    if (previous && !fromItself && now - clip.start < clip.blendIn) {
        // Clips placed end to end: the first carries on under the second while it takes over.
        const float share = ease((now - clip.start) / clip.blendIn);
        only.weight = share;
        layers.insert(layers.begin(), {previous, at(*previous, now), 1.f - share});
    }
    return withOverlays();
}

namespace {
// The slot a slot hangs from in the body, or -1 for the hips.
int parentSlot(int slot) {
    if (slot >= sFingers) {
        const int k = slot - sFingers, side = k / 15, joint = k % 3;
        return joint ? slot - 1 : (side ? sRHand : sLHand);
    }
    switch (slot) {
    case sPelvis: return -1;
    case sLClavicle: case sRClavicle: case sNeck: return sSpine2;
    case sLThigh: case sRThigh: return sPelvis;
    default: return slot - 1;
    }
}
// The nearest slot above `slot` the sample has, or -1.
int presentParent(const std::array<bool, sCount>& has, int slot) {
    int parent = parentSlot(slot);
    while (parent >= 0 && !has[static_cast<std::size_t>(parent)]) parent = parentSlot(parent);
    return parent;
}

// Lays an overlay's parts over a sample, by `weight`: each part takes the overlay's bend at its joint - its turn against
// the part it hangs from - so a hand pose made with MMD's resting arm curls the fingers of a hand held anywhere. What
// hangs below a part moves with it, positions too, so contacts follow a raised arm.
void layOver(RoleSample& out, const Motion& source, const MotionSample& overlay, float weight) {
    std::array<XMVECTOR, sCount> before{}, after{};
    for (int slot = 0; slot < sCount; ++slot) before[slot] = after[slot] = XMVectorSet(out.sample.turn[slot][0], out.sample.turn[slot][1], out.sample.turn[slot][2], out.sample.turn[slot][3]);
    std::array<XMVECTOR, sFingers> placeBefore{}, placeAfter{};
    for (int slot = 0; slot < sFingers; ++slot) placeBefore[slot] = placeAfter[slot] = XMVectorSet(out.sample.place[slot][0], out.sample.place[slot][1], out.sample.place[slot][2], 0.f);
    const auto load = [](const Quat& q) { return XMVectorSet(q[0], q[1], q[2], q[3]); };
    for (int slot = 0; slot < sCount; ++slot) {
        const int parent = presentParent(out.sample.has, slot);
        if (!out.sample.has[slot] || parent < 0) continue;
        auto bend = XMQuaternionMultiply(before[slot], XMQuaternionInverse(before[parent]));
        const int theirs = presentParent(overlay.has, slot);
        if (source.overlay[slot] && overlay.has[slot] && theirs >= 0) {
            auto wanted = XMQuaternionMultiply(load(overlay.turn[slot]), XMQuaternionInverse(load(overlay.turn[theirs])));
            if (XMVectorGetX(XMVector4Dot(wanted, bend)) < 0.f) wanted = -wanted;
            bend = XMQuaternionSlerp(bend, wanted, weight);
        }
        after[slot] = XMQuaternionNormalize(XMQuaternionMultiply(bend, after[parent]));
        if (slot < sFingers && parent < sFingers) {
            const auto change = XMQuaternionMultiply(XMQuaternionInverse(before[parent]), after[parent]);
            placeAfter[slot] = placeAfter[parent] + XMVector3Rotate(placeBefore[slot] - placeBefore[parent], change);
        }
    }
    // Places of joints the sample lacks go along with the nearest one it has.
    for (int slot = 0; slot < sFingers; ++slot) {
        if (out.sample.has[slot]) continue;
        const int parent = presentParent(out.sample.has, slot);
        if (parent >= 0) placeAfter[slot] = placeBefore[slot] + (placeAfter[parent] - placeBefore[parent]);
    }
    for (int slot = 0; slot < sCount; ++slot) {
        if (!out.sample.has[slot]) continue;
        XMFLOAT4 q;
        XMStoreFloat4(&q, after[slot]);
        out.sample.turn[slot] = {q.x, q.y, q.z, q.w};
    }
    for (int slot = 0; slot < sFingers; ++slot) {
        XMFLOAT3 p;
        XMStoreFloat3(&p, placeAfter[slot]);
        out.sample.place[slot] = {p.x, p.y, p.z};
    }
}
}

bool sampleRole(const Pack& pack, int role, const std::vector<RoleLayer>& layers, float sharedScale,
                const std::function<const Motion*(const std::string&)>& motion, RoleSample& out) {
    out = {};
    out.leg = 0.f;
    float total = 0.f, strongest = 0.f;
    std::array<float, sCount> turnTotal{};
    std::array<XMVECTOR, sCount> turns{};
    std::array<XMVECTOR, sFingers> places{};
    std::array<XMVECTOR, sCount> rests{};
    // Two clips blending (a crossfade, a stage change): which way round each joint turns from one clip's pose to the
    // other's is decided once, by the clips' poses where the crossfade begins, not again every frame. Poses nearly half a
    // turn apart (a kiss into all fours) flipped between the two ways round as the newer clip moved, and the body shook
    // through the whole blend, up to half a metre a frame.
    std::size_t blending = 0;
    float meetAt = 0.f;  // where the crossfade began: the latest start among them
    for (const auto& layer : layers)
        if (!layer.overlay && layer.weight > 0.f && motion(layer.clip->motion)) {
            ++blending;
            meetAt = (std::max)(meetAt, layer.clip->start);
        }
    const auto secondsAt = [](const Clip& clip, const Motion& source, float moment) {
        const float length = source.duration();
        const float t = clip.in + (moment - clip.start) * clip.speed;
        return clip.loop && length > 1e-3f ? std::fmod((std::max)(t, 0.f), length) : std::clamp(t, 0.f, length);
    };
    std::array<XMVECTOR, sCount> firstReference{};
    std::array<bool, sCount> referenced{};
    // The facing, as turns from the first clip's: two clips facing opposite ways turn the body round one way, steadily,
    // where adding their directions as arrows met in nothing half way and the body snapped round.
    float firstYaw = 0.f, yawTurned = 0.f;
    bool yawSeen = false;
    constexpr float fullTurn = 6.28318531f;
    const auto& home = pack.roles[static_cast<std::size_t>(std::clamp(role, 0, int(pack.roles.size()) - 1))];
    for (auto& t : turns) t = XMVectorZero();
    for (auto& p : places) p = XMVectorZero();
    for (auto& r : rests) r = XMVectorZero();
    for (const auto& layer : layers) {
        const auto* source = motion(layer.clip->motion);
        if (!source || layer.weight <= 0.f || layer.overlay) continue;
        MotionSample sample;
        sampleMotion(*source, layer.seconds, sample);
        MotionSample reference;
        if (blending > 1) sampleMotion(*source, secondsAt(*layer.clip, *source, meetAt), reference);
        const float unit = 1.f / source->leg, w = layer.weight;
        // The motion's own start is the role's spot; travel carries on from there.
        auto origin = source->places[sPelvis];
        Vec3 drift{};
        if (layer.clip->inPlace && source->frames > 1) {
            const auto& last = source->places[std::size_t(source->frames - 1) * sFingers + sPelvis];
            const float part = std::clamp(layer.seconds / (std::max)(1e-3f, source->duration()), 0.f, 1.f);
            drift = {(last[0] - origin[0]) * part, 0.f, (last[2] - origin[2]) * part};
        }
        if (layer.clip->travel != 1.f) {
            // Its kind's travel setting: the hips' way across the floor shortened or lengthened, the body round them as
            // animated.
            const float keep = 1.f - layer.clip->travel;
            const auto& hips = sample.place[sPelvis];
            drift = {drift[0] + (hips[0] - origin[0] - drift[0]) * keep, 0.f, drift[2] + (hips[2] - origin[2] - drift[2]) * keep};
        }
        for (int slot = 0; slot < sFingers; ++slot) {
            const auto& p = sample.place[slot];
            places[slot] += XMVectorSet((p[0] - origin[0] - drift[0]) * unit, p[1] * unit, (p[2] - origin[2] - drift[2]) * unit, 0) * w;
        }
        for (int slot = 0; slot < sCount; ++slot) {
            rests[slot] += XMVectorSet(source->rest[slot][0], source->rest[slot][1], source->rest[slot][2], 0) * (unit * w);
            if (!sample.has[slot]) continue;
            auto q = XMVectorSet(sample.turn[slot][0], sample.turn[slot][1], sample.turn[slot][2], sample.turn[slot][3]);
            if (blending > 1 && reference.has[slot]) {
                const auto r = XMVectorSet(reference.turn[slot][0], reference.turn[slot][1], reference.turn[slot][2], reference.turn[slot][3]);
                // This clip's turn the same way round as its own where the crossfade began, then that the same way round
                // as the first clip's there.
                if (XMVectorGetX(XMVector4Dot(q, r)) < 0.f) q = -q;
                if (!referenced[slot]) {
                    firstReference[slot] = r;
                    referenced[slot] = true;
                } else if (XMVectorGetX(XMVector4Dot(r, firstReference[slot])) < 0.f) {
                    q = -q;
                }
            } else if (XMVectorGetX(XMVector4Dot(q, turns[slot])) < 0.f) {
                q = -q;
            }
            turns[slot] += q * w;
            turnTotal[slot] += w;
        }
        const auto& clip = *layer.clip;
        float yaw = XMConvertToRadians(home.yaw + clip.yaw), x = home.x + clip.x, z = home.z + clip.z;
        if (clip.shared) {
            // Where the file puts this character, in the space it shares with the others.
            auto spot = XMVector3Transform(XMVectorSet(origin[0], 0, origin[2], 0), XMMatrixRotationY(source->yaw)) * sharedScale;
            if (clip.spacing != 1.f) spot *= clip.spacing;  // its kind's spacing setting
            const auto turned = XMVector3Transform(spot, XMMatrixRotationY(yaw));
            x += XMVectorGetX(turned);
            z += XMVectorGetZ(turned);
            yaw += source->yaw;
        }
        out.x += x * w;
        out.z += z * w;
        out.lift += clip.lift * w;
        out.leg += source->leg * w;
        if (!yawSeen) {
            firstYaw = yaw;
            yawSeen = true;
        }
        yawTurned += std::remainder(yaw - firstYaw, fullTurn) * w;
        total += w;
        if (w > strongest) {
            strongest = w;
            out.floor = clip.floor;
            out.contacts = clip.contacts;
            out.clearance = clip.clearance;
            out.shared = clip.shared;
        }
    }
    if (total <= 1e-4f) return false;
    const float share = 1.f / total;
    for (int slot = 0; slot < sCount; ++slot) {
        XMFLOAT3 rest;
        XMStoreFloat3(&rest, rests[slot] * share);
        out.rest[slot] = {rest.x, rest.y, rest.z};
        // A joint only one of two blending clips moves keeps that clip's turn.
        out.sample.has[slot] = turnTotal[slot] > .25f * total;
        if (!out.sample.has[slot]) {
            out.sample.turn[slot] = {0, 0, 0, 1};
            continue;
        }
        XMFLOAT4 q;
        XMStoreFloat4(&q, XMQuaternionNormalize(turns[slot]));
        out.sample.turn[slot] = {q.x, q.y, q.z, q.w};
    }
    for (int slot = 0; slot < sFingers; ++slot) {
        XMFLOAT3 p;
        XMStoreFloat3(&p, places[slot] * share);
        out.sample.place[slot] = {p.x, p.y, p.z};
    }
    out.x *= share;
    out.z *= share;
    out.lift *= share;
    out.leg *= share;
    out.yaw = std::remainder(firstYaw + yawTurned * share, fullTurn);
    out.weight = (std::min)(1.f, total);
    for (const auto& layer : layers) {
        const auto* source = motion(layer.clip->motion);
        if (!source || !layer.overlay || layer.weight <= 0.f) continue;
        MotionSample sample;
        sampleMotion(*source, layer.seconds, sample);
        layOver(out, *source, sample, (std::min)(1.f, layer.weight));
    }
    return true;
}

}
