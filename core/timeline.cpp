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
    lapped_ = over_ = false;
    repeated_ = round_ = false;
    laps_ = rounds_ = 0;
    inSection_ = 0.;
    queued_.clear();
    section_ = sectionAt(0.);
}

void Timeline::reload(std::shared_ptr<const Pack> pack) {
    const double time = time_, inSection = inSection_;
    const int section = section_, laps = laps_, rounds = rounds_;
    const bool lapped = lapped_, over = over_, pending = pending_, round = round_;
    load(std::move(pack));
    seek(time);
    repeated_ = round_ = round;  // the player's own Loop had it going round already
    if (round) rounds_ = rounds;
    if (section_ < 0 || section_ != section) return;
    laps_ = laps;
    lapped_ = lapped;
    over_ = over;
    inSection_ = inSection;
    // Only a section that still waits for its button can have it pressed.
    pending_ = pending && waitingFor();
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
    lapped_ = over_ = false;
    repeated_ = round_ = false;
    laps_ = rounds_ = 0;
    inSection_ = 0.;
    queued_.clear();
}

const Section* Timeline::waitingFor() const {
    if (!pack_ || section_ < 0 || finished_) return nullptr;
    const auto& section = pack_->sections[section_];
    // Past its end the clock is playing out to the pack's end: nothing waits there, and Next is not pressed again.
    return section.mode == Section::Mode::once || time_ > section.end ? nullptr : &section;
}

bool Timeline::waiting() const { return waitingFor() && !pending_; }

Lap Timeline::lap() const {
    if (!pack_ || finished_) return {};
    Lap lap;
    const bool looping = section_ >= 0 && pack_->sections[static_cast<std::size_t>(section_)].mode == Section::Mode::loop;
    if (looping) {
        const auto& section = pack_->sections[static_cast<std::size_t>(section_)];
        lap = {section.start, section.end, lapped_, !pending_};
    } else if (repeated_) lap = {0.f, static_cast<float>(duration_), false, false, true};
    lap.loops = carries_;
    lap.round = round_;
    lap.over = lap.lapped && over_;
    if (lap.carries()) lap.finish = static_cast<float>(duration_);
    return lap;
}

int Timeline::laps() const {
    // After a looping last section has played out, the clock runs on to the pack's end with that section still current
    // and its count kept: the time past it is in no section.
    if (!pack_ || section_ < 0 || time_ >= pack_->sections[static_cast<std::size_t>(section_)].end) return 0;
    return laps_;
}

double Timeline::rate() const {
    double tempo = pack_ && pack_->tempo != 1.f ? std::clamp(static_cast<double>(pack_->tempo), .05, 10.) : 1.;
    if (rate_ != 1.) tempo *= rate_;
    if (pace_ != 1.) tempo *= pace_;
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

// Whether the player has the waiting stage go on by itself now (setMovesOn).
bool Timeline::movesOn() const {
    const auto* section = waitingFor();
    if (!section) return false;
    if (ownSeconds_ > 0.f && inSection_ >= ownSeconds_) return true;
    if (ownLaps_ <= 0) return false;
    if (section->mode == Section::Mode::hold) return time_ >= section->end;
    // A button that lets the time round play out is pressed during its last, as for the pack's kind.
    return laps_ >= ownLaps_ - (section->finish ? 1 : 0);
}

Timeline::Step Timeline::advance(double seconds) {
    Step step;
    // A stage waiting for Next stage moves on by itself after so long, when the pack's kind says so. A stage whose button
    // lets the time round play out (SexLab's) is pressed during its last time round, so it goes round just so many times.
    if (pack_ && playing_ && !finished_ && waiting()) {
        inSection_ += std::clamp(std::isfinite(seconds) ? seconds : 0., 0., .5);
        const int laps = pack_->advanceLaps - (waitingFor()->finish ? 1 : 0);
        if ((pack_->advanceSeconds > 0.f && inSection_ >= pack_->advanceSeconds) || (pack_->advanceLaps > 0 && laps_ >= laps) || movesOn())
            trigger();
    }
    step.fired.swap(queued_);
    if (!pack_ || !playing_ || finished_ || duration_ <= 0.) return step;
    double left = std::clamp(std::isfinite(seconds) ? seconds : 0., 0., .5);
    // Outside stages the clock runs at the pack's tempo alone (and the rate set from outside).
    double tempo = pack_->tempo != 1.f ? std::clamp(static_cast<double>(pack_->tempo), .05, 10.) : 1.;
    if (rate_ != 1.) tempo *= rate_;
    if (pace_ != 1.) tempo *= pace_;
    const auto reach = [&](double to) {
        if (to <= done_) return;
        collect(done_, to, step.fired);
        done_ = to;
    };
    // A frame can cross several short sections, but never loop without moving.
    for (int guard = 0; guard < 64; ++guard) {
        started_ = true;
        // Past the current section's end - the last stage played out, and the pack runs a little longer (a sound block
        // ending a hair after it, as written to four decimals) - the clock is in no section and plays out to the end,
        // rather than going back to the stage's end and round it again, so that Next had to be pressed once more.
        if (section_ < 0 || time_ > pack_->sections[section_].end) {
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
                    over_ = carries_;
                    ++laps_;
                    time_ = done_ = section.start;
                    step.wrapped = true;
                    step.carried = carries_;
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
                lapped_ = over_ = false;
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
        if (pack_->repeat || loops_) {
            if (carries_) looped_ += time_;
            time_ = done_ = 0.;
            // (A seam the pack does not have itself, and nothing is carried over: everyone comes in again, as at first.)
            repeated_ = pack_->repeat || carries_;
            ++rounds_;
            round_ = carries_;
            section_ = sectionAt(0.);
            lapped_ = over_ = false;
            laps_ = 0;
            inSection_ = 0.;
            pending_ = false;
            step.wrapped = true;
            step.carried = carries_;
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

Timeline::Step Timeline::step(double seconds) {
    if (!pack_ || duration_ <= 0. || !std::isfinite(seconds) || seconds == 0.) return {};
    if (seconds > 0.) {
        if (finished_) return {};
        const bool was = playing_;
        const double outside = rate_, pace = pace_;
        rate_ = pace_ = 1.;  // so a picture is as long at any speed
        playing_ = true;
        auto moved = advance(seconds / rate());
        rate_ = outside;
        pace_ = pace;
        // At the pack's end it stands on its last picture: only playing there ends a scene.
        finished_ = false;
        playing_ = was;
        return moved;
    }
    const auto* section = section_ >= 0 ? &pack_->sections[static_cast<std::size_t>(section_)] : nullptr;
    const double start = !section ? 0. : time_ > section->end ? section->end : section->start;
    const double to = time_ + seconds;
    if (to >= start - 1e-9) {
        time_ = (std::max)(to, start);
        done_ = (std::min)(done_, time_);
        finished_ = false;
        return {};
    }
    if (section && lapped_) {
        // The end of the time round before.
        const double length = section->end - section->start;
        looped_ -= length;
        time_ = done_ = (std::max)(static_cast<double>(section->start), to + length);
        lapped_ = --laps_ > 0;
        return {};
    }
    if (to < 0. && rounds_ > 0) {
        // The end of the whole pack's round before.
        if (round_) looped_ -= duration_;
        time_ = done_ = (std::max)(0., to + duration_);
        section_ = sectionAt(time_);
        lapped_ = over_ = pending_ = finished_ = false;
        laps_ = 0;
        inSection_ = 0.;
        repeated_ = --rounds_ > 0 && repeated_;
        round_ = round_ && repeated_;
        return {};
    }
    seek((std::max)(0., to));
    return {};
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

float sourceTime(const Clip& clip, float moment) {
    return (std::max)(0.f, clip.in + (moment - clip.start) * clip.speed);
}

float motionTime(const Clip& clip, const Motion& source, float time) {
    const float length = source.duration();
    return clip.loop && length > 1e-3f ? std::fmod(time, length) : (std::min)(time, length);
}
}

std::vector<RoleLayer> roleAt(const Pack& pack, int role, double seconds,
                              const std::function<const Motion*(const std::string&)>& motion, const Lap* lap) {
    std::vector<RoleLayer> layers;
    float now = static_cast<float>(seconds);
    const float finish = pack.duration();
    const auto layerAt = [&](const Clip& clip, const Motion& source, float moment, float weight, bool overlay = false) {
        const float raw = sourceTime(clip, moment);
        return RoleLayer{&clip, motionTime(clip, source, raw), weight, overlay, raw};
    };
    const auto end = [](const Clip& clip) { return clip.start + clip.length; };
    const auto overlays = [&](const Clip& clip) {
        const auto* source = motion(clip.motion);
        return source && source->overlays();
    };
    // A looping stage whose edge lies a hair off its clip's - it starts at 13.3300 and the clip at 13.3333 - has the edge
    // of the clip beside it for that hair, and at the end of every lap, or its start, the body would leap there and back.
    // Between the player's own laps the stage's clip has those moments too.
    if (lap && lap->carries())
        for (const auto& clip : pack.clips) {
            constexpr float hair = .02f;  // as clips that meet are told (neighbour, below)
            if (clip.role != role || !motion(clip.motion)) continue;
            if (lap->over && now < clip.start && clip.start <= lap->start + hair) now = clip.start;
            if (lap->loops && lap->wraps && clip.start >= lap->end - hair && clip.start < lap->end && now >= clip.start)
                now = std::nextafter(clip.start, 0.f);
        }
    // Overlays (a hand pose, a head turn) lie over the clips under them, which play as if they were not there; with
    // nothing under them at this moment they play as whole bodies, as any clip.
    std::vector<RoleLayer> over;
    for (const auto& clip : pack.clips) {
        if (clip.role != role || now < clip.start || now > end(clip) || (now == end(clip) && now < finish)) continue;
        const auto* source = motion(clip.motion);
        if (!source) continue;
        const bool overlay = source->overlays();
        (overlay ? over : layers).push_back(layerAt(clip, *source, now, 1.f, overlay));
    }
    // The player's own Loop never gives a body back to the game at the seam: where a role's last clip ends a little before
    // the pack does (a song running on, dances that end apart), or its first begins a little after, it holds the edge of
    // that clip meanwhile. A role away for longer than that is away because the pack has it so, and leaves and comes back
    // by its own blends.
    constexpr float longestPause = 3.f;  // seconds
    float first = finish, last = 0.f;
    const Clip* firstClip = nullptr;
    const Clip* lastClip = nullptr;
    if (lap && (lap->loops || lap->round))
        for (const auto& clip : pack.clips) {
            if (clip.role != role || !motion(clip.motion) || overlays(clip)) continue;
            if (!firstClip || clip.start < first) {
                first = clip.start;
                firstClip = &clip;
            }
            if (!lastClip || end(clip) > last) {
                last = end(clip);
                lastClip = &clip;
            }
        }
    const bool staysOn = firstClip && first <= longestPause && finish - last <= longestPause;
    if (staysOn && layers.empty()) {
        if (lap->loops && now >= last) {
            // Just short of its end, where a clip whose motion loops would be at its first frame again.
            const auto& source = *motion(lastClip->motion);
            auto edge = layerAt(*lastClip, source, last, 1.f);
            edge.sourceTime = std::nextafter(edge.sourceTime, 0.f);
            edge.seconds = motionTime(*lastClip, source, edge.sourceTime);
            layers.push_back(edge);
        }
        else if (lap->round && now < first) layers.push_back(layerAt(*firstClip, *motion(firstClip->motion), first, 1.f));
    }
    // The clip the pack ends with, and the one it starts with once it has gone round.
    const auto runsOn = [&](const Clip& clip) { return (pack.repeat && end(clip) >= finish) || (staysOn && lap->loops && end(clip) >= last - 1e-4f); };
    const auto ranOn = [&](const Clip& clip) { return staysOn && lap->round && clip.start <= first + 1e-4f; };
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
        if (nearest) layers.push_back(layerAt(*nearest, *motion(nearest->motion), std::clamp(now, nearest->start, end(*nearest)), 1.f));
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
                        : other.start > clip.start && other.start <= end(clip) + .02f && end(other) >= end(clip) - .02f)) return &other;
        return nullptr;
    };
    const auto spansLap = [&](const Clip& clip) {
        return lap && clip.loopBlend > 0.f && clip.start <= lap->start + 1e-4f && end(clip) >= lap->end - 1e-4f;
    };
    const bool afterWrap = lap && (lap->lapped || lap->packWrapped);
    const auto laidAlike = [&](const Clip& other) { return other.role == role && motion(other.motion) && overlays(other); };
    // Each overlay fades in and out over its own blends.
    const auto withOverlays = [&]() {
        for (auto& layer : over) {
            const auto& clip = *layer.clip;
            const bool carriesOver = spansLap(clip);
            const auto carried = carriedOver(pack.clips, clip, lap ? *lap : Lap{}, clip.blendOut, laidAlike);
            if (now > carried.to) continue;
            if (clip.blendIn > 0.f && !(carriesOver && afterWrap) && !carried.in)
                layer.weight = (std::min)(layer.weight, ease((now - carried.from) / clip.blendIn));
            if (clip.blendOut > 0.f && !(carriesOver && lap->wraps) && !(pack.repeat && end(clip) >= finish) && !carried.out)
                layer.weight = (std::min)(layer.weight, ease((carried.to - now) / clip.blendOut));
            if (layer.weight > 0.f) layers.push_back(layer);
        }
        if (afterWrap) {
            // A clip must play across both ends of this section to blend back into itself.
            for (auto& layer : layers) {
                const auto& clip = *layer.clip;
                const float span = (std::min)(clip.loopBlend, (lap->end - lap->start) * .25f);
                if (!spansLap(clip) || now < lap->start || now >= lap->start + span) continue;
                // An authored overlap already has its own blend weights, which can differ at the two edges.
                if (!layer.overlay && std::any_of(pack.clips.begin(), pack.clips.end(), [&](const Clip& other) {
                    return &other != &clip && other.role == role && other.start < lap->end && end(other) > lap->start &&
                           (other.start < lap->start + span || end(other) >= lap->end - 1e-4f) &&
                           motion(other.motion) && overlays(other) == underOverlay;
                })) continue;
                layer.incomingTime = sourceTime(clip, (std::max)(lap->start, clip.start));
                layer.outgoingWeight = 1.f - ease((now - lap->start) / span);
                // An exact source wrap at the end belongs to the outgoing lap's last frame here.
                layer.outgoingTime = std::nextafter(sourceTime(clip, (std::min)(lap->end, end(clip))), 0.f);
            }
        }
        return layers;
    };
    std::stable_sort(layers.begin(), layers.end(), [](const RoleLayer& a, const RoleLayer& b) { return a.clip->start < b.clip->start; });
    // One that runs a hair into the next (a stage's times rounded, a clip dropped a frame late) meets it: the next takes
    // over by its own blend, below. Faded over that hair instead, the body cut from one to the other within a frame.
    for (std::size_t i = 0; i + 1 < layers.size();)
        if (std::any_of(layers.begin() + static_cast<std::ptrdiff_t>(i) + 1, layers.end(), [&](const RoleLayer& later) { return end(*layers[i].clip) - later.clip->start <= .02f; }))
            layers.erase(layers.begin() + static_cast<std::ptrdiff_t>(i));
        else ++i;
    if (layers.size() > 2) layers.erase(layers.begin(), layers.end() - 2);
    if (layers.size() == 2) {
        // Overlapping clips cross-fade over their overlap.
        const float overlap = end(*layers[0].clip) - layers[1].clip->start;
        const float share = ease((now - layers[1].clip->start) / overlap);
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
    const bool fromItself = afterWrap && std::abs(clip.start - lap->start) < .02f && (lap->lapped || spansLap(clip));
    const bool intoItself = lap && lap->wraps && std::abs(end(clip) - lap->end) < .02f;
    // The body eases in from the game and back to it, but never between clips that meet.
    if (!previous && !fromItself && !ranOn(clip) && clip.blendIn > 0.f) only.weight = (std::min)(only.weight, ease((now - clip.start) / clip.blendIn));
    if (!next && !intoItself && clip.blendOut > 0.f && !runsOn(clip))
        only.weight = (std::min)(only.weight, ease((end(clip) - now) / clip.blendOut));
    if (previous && !fromItself && end(*previous) <= clip.start + .02f && now - clip.start < clip.blendIn) {
        // Clips placed end to end: the first carries on under the second while it takes over.
        const float share = ease((now - clip.start) / clip.blendIn);
        only.weight = share;
        const auto& source = *motion(previous->motion);
        auto outgoing = layerAt(*previous, source, now, 1.f - share);
        if (previous->holdLast) {
            outgoing.sourceTime = std::nextafter(sourceTime(*previous, end(*previous)), 0.f);
            outgoing.seconds = motionTime(*previous, source, outgoing.sourceTime);
            outgoing.frozen = true;
        }
        layers.insert(layers.begin(), outgoing);
    }
    return withOverlays();
}

namespace {
void samplePlaced(const Motion& source, const Clip& clip, float seconds, bool overlay, MotionSample& out) {
    sampleMotion(source, seconds, out);
    if (overlay) return;
    const auto& origin = source.places[sPelvis];
    Vec3 drift{};
    if (clip.inPlace && source.frames > 1) {
        const auto& last = source.places[std::size_t(source.frames - 1) * sFingers + sPelvis];
        const float part = std::clamp(seconds / (std::max)(1e-3f, source.duration()), 0.f, 1.f);
        drift = {(last[0] - origin[0]) * part, 0.f, (last[2] - origin[2]) * part};
    }
    if (clip.travel != 1.f) {
        const float keep = 1.f - clip.travel;
        const auto& hips = out.place[sPelvis];
        drift[0] += (hips[0] - origin[0] - drift[0]) * keep;
        drift[2] += (hips[2] - origin[2] - drift[2]) * keep;
    }
    for (auto& p : out.place) {
        p[0] = p[0] - origin[0] - drift[0];
        p[2] = p[2] - origin[2] - drift[2];
    }
}

void blendSample(MotionSample& to, const MotionSample& from, const MotionSample& seam, float weight) {
    if (weight >= 1.f) {
        to = from;
        return;
    }
    const auto quat = [](const Quat& q) { return XMVectorSet(q[0], q[1], q[2], q[3]); };
    for (int slot = 0; slot < sCount; ++slot) {
        if (!to.has[slot]) continue;
        const auto reference = quat(seam.turn[slot]);
        auto a = quat(to.turn[slot]), b = quat(from.turn[slot]);
        // Keep the turn chosen at the seam as the incoming animation moves.
        if (XMVectorGetX(XMVector4Dot(reference, a)) < 0.f) a = -a;
        if (XMVectorGetX(XMVector4Dot(reference, b)) < 0.f) b = -b;
        XMFLOAT4 q;
        XMStoreFloat4(&q, XMQuaternionNormalize(XMVectorLerp(a, b, weight)));
        to.turn[slot] = {q.x, q.y, q.z, q.w};
    }
    for (int slot = 0; slot < sFingers; ++slot)
        for (int axis = 0; axis < 3; ++axis)
            to.place[slot][axis] += (from.place[slot][axis] - to.place[slot][axis]) * weight;
}

void sampleLoop(const Motion& source, const Clip& clip, float time, float seconds, bool overlay, MotionSample& out) {
    samplePlaced(source, clip, seconds, overlay, out);
    if (!clip.loop || clip.loopBlend <= 0.f || time < source.duration() || time - seconds <= clip.in) return;
    const float span = (std::min)(clip.loopBlend * clip.speed, source.duration() * .25f);
    if (seconds >= span) return;
    MotionSample last, seam;
    samplePlaced(source, clip, source.duration(), overlay, last);
    sampleMotion(source, 0.f, seam);
    blendSample(out, last, seam, 1.f - ease(seconds / span));
}

void sampleLayer(const Motion& source, const RoleLayer& layer, MotionSample& out) {
    const auto& clip = *layer.clip;
    sampleLoop(source, clip, layer.sourceTime, layer.seconds, layer.overlay, out);
    if (layer.outgoingWeight <= 0.f) return;
    MotionSample last, seam;
    sampleLoop(source, clip, layer.outgoingTime, motionTime(clip, source, layer.outgoingTime), layer.overlay, last);
    sampleLoop(source, clip, layer.incomingTime, motionTime(clip, source, layer.incomingTime), true, seam);
    blendSample(out, last, seam, layer.outgoingWeight);
}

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
        sampleLayer(*source, layer, sample);
        MotionSample reference;
        if (blending > 1) {
            const float time = layer.frozen ? layer.sourceTime : sourceTime(*layer.clip, meetAt);
            sampleLoop(*source, *layer.clip, time, motionTime(*layer.clip, *source, time), true, reference);
        }
        const float unit = 1.f / source->leg, w = layer.weight;
        for (int slot = 0; slot < sFingers; ++slot) {
            const auto& p = sample.place[slot];
            places[slot] += XMVectorSet(p[0] * unit, p[1] * unit, p[2] * unit, 0) * w;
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
            const auto& origin = source->places[sPelvis];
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
        sampleLayer(*source, layer, sample);
        layOver(out, *source, sample, (std::min)(1.f, layer.weight));
    }
    return true;
}

bool SeamCarry::over(RoleSample& sample, float seconds, bool seam, float lap) {
    const auto quat = [](const Quat& q) { return XMVectorSet(q[0], q[1], q[2], q[3]); };
    const auto kept = [](FXMVECTOR v) {
        XMFLOAT4 q;
        XMStoreFloat4(&q, v);
        return Quat{q.x, q.y, q.z, q.w};
    };
    // A turn taken so far of the way, the short way round.
    const auto part = [](FXMVECTOR turn, float share) {
        const auto q = XMVectorGetW(turn) < 0.f ? XMVectorNegate(turn) : turn;
        return XMQuaternionSlerp(XMQuaternionIdentity(), q, share);
    };
    const auto place = [](const RoleSample& s, int slot) { return XMVectorSet(s.sample.place[slot][0], s.sample.place[slot][1], s.sample.place[slot][2], 0.f); };
    const auto keptPlace = [](FXMVECTOR v) {
        XMFLOAT3 p;
        XMStoreFloat3(&p, v);
        return Vec3{p.x, p.y, p.z};
    };
    // A joint goes round with the part it hangs from, as it does in a body: moved straight from one pose to the other, a
    // leg between two strides would come up short on the way, and its knee flip over. -1: placed by itself.
    const auto hangsFrom = [&](const RoleSample& s, int slot) {
        const int parent = s.sample.has[slot] ? presentParent(s.sample.has, slot) : -1;
        return parent >= 0 && last_.sample.has[slot] && last_.sample.has[parent] ? parent : -1;
    };
    constexpr float fullTurn = 6.28318531f;
    // How fast each part of a body goes from one sample to another, a second.
    const auto paceOf = [&](const RoleSample& a, const RoleSample& b, float time) {
        Pace pace;
        for (int slot = 0; slot < sCount; ++slot) {
            if (!a.sample.has[slot] || !b.sample.has[slot]) continue;
            auto turn = XMQuaternionMultiply(XMQuaternionInverse(quat(a.sample.turn[slot])), quat(b.sample.turn[slot]));
            if (XMVectorGetW(turn) < 0.f) turn = XMVectorNegate(turn);
            const float half = std::acos(std::clamp(XMVectorGetW(turn), -1.f, 1.f)), sine = std::sin(half);
            XMFLOAT3 spin;
            XMStoreFloat3(&spin, XMVectorScale(turn, (sine > 1e-6f ? 2.f * half / sine : 2.f) / time));
            pace.spin[slot] = {spin.x, spin.y, spin.z};
        }
        for (int slot = 0; slot < sFingers; ++slot)
            for (int axis = 0; axis < 3; ++axis) pace.move[slot][axis] = (b.sample.place[slot][axis] - a.sample.place[slot][axis]) / time;
        pace.x = (b.x - a.x) / time;
        pace.z = (b.z - a.z) / time;
        pace.yaw = std::remainder(b.yaw - a.yaw, fullTurn) / time;
        return pace;
    };
    // The furthest any joint has gone from one sample to another, legs, with the body's own way through the scene (its
    // metres near enough legs for this).
    const auto apart = [&](const RoleSample& a, const RoleSample& b) {
        float most = 0.f;
        for (int slot = 0; slot < sFingers; ++slot) {
            if (!a.sample.has[slot] || !b.sample.has[slot]) continue;
            const auto &p = a.sample.place[slot], &q = b.sample.place[slot];
            most = (std::max)(most, std::hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]));
        }
        return most + std::hypot(a.x - b.x, a.z - b.z) + .3f * std::abs(std::remainder(a.yaw - b.yaw, fullTurn));
    };
    constexpr float cut = 15.f;  // legs a second: faster than any movement, so a cut between poses
    bool rules = false;
    putBack_ = false;
    if (seam && have_) {
        // Where the body would be by now had it gone on as it was moving: the frame the clock goes round in is as long
        // as any other, and held still for it the body would hitch. (Not on from a cut: that was no movement.)
        const float ahead = moving_ && between_ > 1e-4f && apart(before_, last_) < cut * between_ ? (std::min)(seconds / between_, 2.f) : 0.f;
        RoleSample on = last_;
        for (int slot = 0; slot < sCount; ++slot) {
            turn_[slot] = {0, 0, 0, 1};
            for (int axis = 0; axis < 3; ++axis) rest_[slot][axis] = last_.rest[slot][axis] - sample.rest[slot][axis];
            if (!last_.sample.has[slot] || !sample.sample.has[slot]) continue;
            auto then = quat(last_.sample.turn[slot]);
            if (ahead > 0.f && before_.sample.has[slot])
                then = XMQuaternionMultiply(then, part(XMQuaternionMultiply(XMQuaternionInverse(quat(before_.sample.turn[slot])), then), ahead));
            turn_[slot] = kept(XMQuaternionNormalize(XMQuaternionMultiply(XMQuaternionInverse(quat(sample.sample.turn[slot])), then)));
        }
        const auto further = [&](float before, float now) { return now + (now - before) * ahead; };
        for (int slot = 0; slot < sFingers; ++slot)
            for (int axis = 0; axis < 3; ++axis) on.sample.place[slot][axis] = further(before_.sample.place[slot][axis], last_.sample.place[slot][axis]);
        on.x = further(before_.x, last_.x);
        on.z = further(before_.z, last_.z);
        on.yaw = last_.yaw + std::remainder(last_.yaw - before_.yaw, fullTurn) * ahead;
        // Someone whose animation has walked further than this from where it starts is put back there, as the pack's own
        // loop does, and only the pose is carried over: gone over in a moment, they were dragged back across the floor.
        constexpr float furthest = 2.f;  // metres
        const auto hips = [&](const RoleSample& s) {
            return XMVectorSet(s.x, 0.f, s.z, 0.f) + XMVector3Rotate(XMVectorScale(XMVectorSetY(place(s, sPelvis), 0.f), s.leg), XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), s.yaw));
        };
        if (XMVectorGetX(XMVector3Length(hips(on) - hips(sample))) > furthest) {
            putBack_ = true;
            const float x = sample.sample.place[sPelvis][0] - on.sample.place[sPelvis][0], z = sample.sample.place[sPelvis][2] - on.sample.place[sPelvis][2];
            for (auto& p : on.sample.place) {
                p[0] += x;
                p[2] += z;
            }
            on.x = sample.x;
            on.z = sample.z;
        }
        for (int slot = 0; slot < sFingers; ++slot) {
            const int parent = hangsFrom(sample, slot);
            auto between = XMVectorSubtract(place(on, slot), place(sample, slot));
            if (parent >= 0) between = XMVectorSubtract(XMVectorSubtract(place(on, slot), place(on, parent)),
                                                        XMVector3Rotate(XMVectorSubtract(place(sample, slot), place(sample, parent)), quat(turn_[parent])));
            place_[slot] = keptPlace(between);
        }
        x_ = on.x - sample.x;
        z_ = on.z - sample.z;
        yaw_ = std::remainder(on.yaw - sample.yaw, fullTurn);
        lift_ = last_.lift - sample.lift;
        // An eased way goes half as fast again in its middle as on the whole, and the new lap's own movement comes on
        // top: three times as long as its fastest movement would take keeps the whole near that.
        constexpr float shortest = .2f, longest = 1.2f, slowest = .5f;  // seconds, and legs a second
        at_ = 0.f;
        span_ = (std::min)(std::clamp(3.f * apart(on, sample) / (std::max)(fastest_, slowest), shortest, longest), .6f * lap);
        // And its pace: known now for the lap that ends, and for the new one by the next frame.
        push_ = {};
        pacing_ = ahead > 0.f;
        if (pacing_) {
            pace_ = paceOf(before_, last_, between_);
            first_ = sample;
        }
        rules = last_.floor != sample.floor || last_.contacts != sample.contacts || last_.clearance != sample.clearance;
    } else if (span_ > 0.f) {
        at_ += seconds;
        if (pacing_ && seconds > 0.f) {
            pacing_ = false;
            if (apart(first_, sample) < cut * seconds) {
                const auto now = paceOf(first_, sample, seconds);
                for (int slot = 0; slot < sCount; ++slot) {
                    // The new lap's turning, as it comes out with what is still to be worked off laid over it.
                    XMFLOAT3 spin;
                    XMStoreFloat3(&spin, XMVector3Rotate(XMVectorSet(now.spin[slot][0], now.spin[slot][1], now.spin[slot][2], 0.f), quat(turn_[slot])));
                    push_.spin[slot] = {pace_.spin[slot][0] - spin.x, pace_.spin[slot][1] - spin.y, pace_.spin[slot][2] - spin.z};
                }
                for (int slot = 0; slot < sFingers; ++slot)
                    for (int axis = 0; axis < 3; ++axis) push_.move[slot][axis] = pace_.move[slot][axis] - now.move[slot][axis];
                push_.x = pace_.x - now.x;
                push_.z = pace_.z - now.z;
                push_.yaw = pace_.yaw - now.yaw;
            }
        }
        if (at_ >= span_) span_ = 0.f;
    }
    const bool own = span_ <= 0.f;
    if (!own) {
        const float share = 1.f - ease(at_ / span_);
        // The old pace goes over into the new lap's within a moment, rather than from one frame to the next: the body
        // coasts on by the difference between them - as fast as that at first, a tenth of a second and it is spent -
        // and comes back unhurried. Seconds of that difference it is out by.
        constexpr float moment = .1f;
        const RoleSample raw = sample;
        const float left = 1.f - at_ / span_, pushed = at_ * std::exp(-at_ / moment) * left * left;
        for (int slot = 0; slot < sCount; ++slot) {
            for (int axis = 0; axis < 3; ++axis) sample.rest[slot][axis] += rest_[slot][axis] * share;
            if (!sample.sample.has[slot]) continue;
            auto turn = XMQuaternionMultiply(quat(sample.sample.turn[slot]), part(quat(turn_[slot]), share));
            const auto spin = XMVectorSet(push_.spin[slot][0] * pushed, push_.spin[slot][1] * pushed, push_.spin[slot][2] * pushed, 0.f);
            if (const float angle = XMVectorGetX(XMVector3Length(spin)); angle > 1e-6f) turn = XMQuaternionMultiply(turn, XMQuaternionRotationAxis(spin, angle));
            sample.sample.turn[slot] = kept(XMQuaternionNormalize(turn));
        }
        for (int slot = 0; slot < sFingers; ++slot) {
            const int parent = hangsFrom(raw, slot);
            auto at = XMVectorAdd(place(raw, slot), XMVectorScale(XMVectorSet(push_.move[slot][0], push_.move[slot][1], push_.move[slot][2], 0.f), pushed));
            if (parent >= 0)
                at = XMVectorAdd(place(sample, parent), XMVector3Rotate(XMVectorSubtract(place(raw, slot), place(raw, parent)),
                                                                       XMQuaternionMultiply(XMQuaternionInverse(quat(raw.sample.turn[parent])), quat(sample.sample.turn[parent]))));
            sample.sample.place[slot] = keptPlace(XMVectorAdd(at, XMVectorScale(XMVectorSet(place_[slot][0], place_[slot][1], place_[slot][2], 0.f), share)));
        }
        sample.x += x_ * share + push_.x * pushed;
        sample.z += z_ * share + push_.z * pushed;
        sample.yaw = std::remainder(sample.yaw + yaw_ * share + push_.yaw * pushed, fullTurn);
        sample.lift += lift_ * share;
    }
    if (seconds > 0.f) {
        if (own && have_) {
            const float speed = apart(last_, sample) / seconds;
            if (speed < cut) fastest_ = (std::max)(fastest_, speed);
        }
        before_ = last_;
        moving_ = have_;
        between_ = seconds;
    }
    last_ = sample;
    have_ = true;
    return rules;
}

}
