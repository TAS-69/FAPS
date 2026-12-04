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
    time_ = done_ = 0.;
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
    queued_.clear();
}

const Section* Timeline::waitingFor() const {
    if (!pack_ || section_ < 0 || finished_) return nullptr;
    const auto& section = pack_->sections[section_];
    return section.mode == Section::Mode::once ? nullptr : &section;
}

bool Timeline::waiting() const { return waitingFor() && !pending_; }

double Timeline::rate() const {
    if (!pack_ || section_ < 0) return 1.;
    const auto& section = pack_->sections[static_cast<std::size_t>(section_)];
    const double span = section.end - section.start;
    return section.speedAt(span > 1e-6 ? static_cast<float>((time_ - section.start) / span) : 0.f);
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
    step.fired.swap(queued_);
    if (!pack_ || !playing_ || finished_ || duration_ <= 0.) return step;
    double left = std::clamp(std::isfinite(seconds) ? seconds : 0., 0., .5);
    const auto reach = [&](double to) {
        if (to <= done_) return;
        collect(done_, to, step.fired);
        done_ = to;
    };
    // A frame can cross several short sections, but never loop without moving.
    for (int guard = 0; guard < 64; ++guard) {
        started_ = true;
        if (section_ < 0) {
            const double to = (std::min)(time_ + left, duration_);
            reach(to);
            left -= to - time_;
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
                if (left <= 0.) break;
                continue;
            }
            // After the last section the timeline plays out to its end.
            const double to = (std::min)(time_ + left, duration_);
            reach(to);
            left -= to - time_;
            time_ = to;
            if (time_ < duration_) break;
        }
        if (pack_->repeat) {
            time_ = done_ = 0.;
            section_ = sectionAt(0.);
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
                              const std::function<const Motion*(const std::string&)>& motion) {
    std::vector<RoleLayer> layers;
    const float now = static_cast<float>(seconds), finish = pack.duration();
    const auto at = [&](const Clip& clip, float moment) {
        const auto* source = motion(clip.motion);
        const float length = source ? source->duration() : 0.f;
        const float t = clip.in + (moment - clip.start) * clip.speed;
        return clip.loop && length > 1e-3f ? std::fmod(t, length) : (std::min)(t, length);
    };
    const auto end = [](const Clip& clip) { return clip.start + clip.length; };
    // The clip this one follows or leads without a gap, if any.
    const auto neighbour = [&](const Clip& clip, bool before) -> const Clip* {
        for (const auto& other : pack.clips)
            if (&other != &clip && other.role == role && motion(other.motion) &&
                (before ? other.start < clip.start && end(other) >= clip.start - .02f
                        : other.start > clip.start && other.start <= end(clip) + .02f)) return &other;
        return nullptr;
    };
    for (const auto& clip : pack.clips) {
        if (clip.role != role || now < clip.start || now > end(clip) || (now == end(clip) && now < finish)) continue;
        if (!motion(clip.motion)) continue;
        layers.push_back({&clip, at(clip, now), 1.f});
    }
    if (layers.empty()) return layers;
    std::stable_sort(layers.begin(), layers.end(), [](const RoleLayer& a, const RoleLayer& b) { return a.clip->start < b.clip->start; });
    if (layers.size() > 2) layers.erase(layers.begin(), layers.end() - 2);
    if (layers.size() == 2) {
        // Overlapping clips cross-fade over their overlap.
        const float overlap = end(*layers[0].clip) - layers[1].clip->start;
        const float share = overlap > 1e-3f ? ease((now - layers[1].clip->start) / overlap) : 1.f;
        layers[0].weight = 1.f - share;
        layers[1].weight = share;
        return layers;
    }
    auto& only = layers[0];
    const auto& clip = *only.clip;
    const auto* previous = neighbour(clip, true);
    const auto* next = neighbour(clip, false);
    // The body eases in from the game and back to it, but never between clips that meet.
    if (!previous && clip.blendIn > 0.f) only.weight = (std::min)(only.weight, ease((now - clip.start) / clip.blendIn));
    if (!next && clip.blendOut > 0.f && !(pack.repeat && end(clip) >= finish))
        only.weight = (std::min)(only.weight, ease((end(clip) - now) / clip.blendOut));
    if (previous && now - clip.start < clip.blendIn) {
        // Clips placed end to end: the first carries on under the second while it takes over.
        const float share = ease((now - clip.start) / clip.blendIn);
        only.weight = share;
        layers.insert(layers.begin(), {previous, at(*previous, now), 1.f - share});
    }
    return layers;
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
    auto facing = XMVectorZero();
    const auto& home = pack.roles[static_cast<std::size_t>(std::clamp(role, 0, int(pack.roles.size()) - 1))];
    for (auto& t : turns) t = XMVectorZero();
    for (auto& p : places) p = XMVectorZero();
    for (auto& r : rests) r = XMVectorZero();
    for (const auto& layer : layers) {
        const auto* source = motion(layer.clip->motion);
        if (!source || layer.weight <= 0.f) continue;
        MotionSample sample;
        sampleMotion(*source, layer.seconds, sample);
        const float unit = 1.f / source->leg, w = layer.weight;
        // The motion's own start is the role's spot; travel carries on from there.
        auto origin = source->places[sPelvis];
        Vec3 drift{};
        if (layer.clip->inPlace && source->frames > 1) {
            const auto& last = source->places[std::size_t(source->frames - 1) * sFingers + sPelvis];
            const float part = std::clamp(layer.seconds / (std::max)(1e-3f, source->duration()), 0.f, 1.f);
            drift = {(last[0] - origin[0]) * part, 0.f, (last[2] - origin[2]) * part};
        }
        for (int slot = 0; slot < sFingers; ++slot) {
            const auto& p = sample.place[slot];
            places[slot] += XMVectorSet((p[0] - origin[0] - drift[0]) * unit, p[1] * unit, (p[2] - origin[2] - drift[2]) * unit, 0) * w;
        }
        for (int slot = 0; slot < sCount; ++slot) {
            rests[slot] += XMVectorSet(source->rest[slot][0], source->rest[slot][1], source->rest[slot][2], 0) * (unit * w);
            if (!sample.has[slot]) continue;
            auto q = XMVectorSet(sample.turn[slot][0], sample.turn[slot][1], sample.turn[slot][2], sample.turn[slot][3]);
            if (XMVectorGetX(XMVector4Dot(q, turns[slot])) < 0.f) q = -q;
            turns[slot] += q * w;
            turnTotal[slot] += w;
        }
        const auto& clip = *layer.clip;
        float yaw = XMConvertToRadians(home.yaw + clip.yaw), x = home.x + clip.x, z = home.z + clip.z;
        if (clip.shared) {
            // Where the file puts this character, in the space it shares with the others.
            const auto spot = XMVector3Transform(XMVectorSet(origin[0], 0, origin[2], 0), XMMatrixRotationY(source->yaw)) * sharedScale;
            const auto turned = XMVector3Transform(spot, XMMatrixRotationY(yaw));
            x += XMVectorGetX(turned);
            z += XMVectorGetZ(turned);
            yaw += source->yaw;
        }
        out.x += x * w;
        out.z += z * w;
        out.lift += clip.lift * w;
        out.leg += source->leg * w;
        facing += XMVectorSet(std::sin(yaw), 0, std::cos(yaw), 0) * w;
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
    out.yaw = std::atan2(XMVectorGetX(facing), XMVectorGetZ(facing));
    out.weight = (std::min)(1.f, total);
    return true;
}

}
