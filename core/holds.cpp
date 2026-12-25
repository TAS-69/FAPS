#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "holds.h"

#include "fit.h"
#include "lang.h"

#include <DirectXMath.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

namespace faps {
namespace {
using namespace DirectX;

constexpr int holders[]{spLHand, spRHand, spLFoot, spRFoot};
constexpr double step = .1;          // seconds between looks
constexpr float touching = .045f;    // metres between surfaces that still count as a hold
constexpr double shortest = .4;      // seconds a hold must last

struct Placed { XMVECTOR centre; float radius; };

std::string lower(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}
}

std::string describeLock(const Pack& pack, const Lock& lock) {
    const auto who = [&](int role) { return role >= 0 && role < static_cast<int>(pack.roles.size()) ? pack.roles[static_cast<std::size_t>(role)].name : std::string("?"); };
    // In lower case within the English sentence; another language's as its list has them.
    const auto part = [](const std::string& id) {
        const std::string label = spotInfo(spotIndex(id)).label, words = lang::trc("body part", label.c_str());
        return words == label ? lower(label) : words;
    };
    // Translators: a hold's name when it has none: "Kliff's left hand on their hips", and "Kliff's left hand on Lyselia's hips". The
    // two parts of the body read as in their list, capital letter and all.
    if (lock.role == lock.other) return TRF("{name}'s {part} on their {place}", {"name", who(lock.role)}, {"part", part(lock.part)}, {"place", part(lock.otherPart)});
    return TRF("{name}'s {part} on {other}'s {place}", {"name", who(lock.role)}, {"part", part(lock.part)}, {"other", who(lock.other)}, {"place", part(lock.otherPart)});
}

std::vector<Lock> findHolds(const Pack& pack, const std::function<const Motion*(const std::string&)>& motion) {
    std::vector<Lock> found;
    const double duration = pack.duration();
    const int roles = static_cast<int>(pack.roles.size());
    if (roles < 2 || duration <= 0.) return found;
    // What each holder touches at each look: the partner and their spot, or nothing.
    struct Touch { int other = -1, spot = -1; };
    const int looks = static_cast<int>(duration / step) + 1;
    std::map<std::pair<int, int>, std::vector<Touch>> touches;
    for (int look = 0; look < looks; ++look) {
        const double t = look * step;
        std::vector<std::vector<Placed>> bodies(static_cast<std::size_t>(roles));
        for (int role = 0; role < roles; ++role) {
            RoleSample sample;
            if (!sampleRole(pack, role, roleAt(pack, role, t, motion), 1.f, motion, sample) || sample.weight < .5f) continue;
            const auto turn = XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), sample.yaw);
            auto& body = bodies[static_cast<std::size_t>(role)];
            for (int spot = 0; spot < spCount; ++spot) {
                const auto ball = Fit::sourceSpot(sample.sample, spot);
                const auto local = XMVectorSet(ball.centre[0], ball.centre[1], ball.centre[2], 0) * sample.leg;
                body.push_back({XMVector3Rotate(local, turn) + XMVectorSet(sample.x, sample.lift, sample.z, 0), ball.radius * sample.leg});
            }
        }
        for (int role = 0; role < roles; ++role) {
            const auto& body = bodies[static_cast<std::size_t>(role)];
            if (body.empty()) continue;
            for (const int holder : holders) {
                Touch best;
                float closest = touching;
                for (int other = 0; other < roles; ++other) {
                    const auto& partner = bodies[static_cast<std::size_t>(other)];
                    if (other == role || partner.empty()) continue;
                    for (int spot = 0; spot < spCount; ++spot) {
                        const float gap = XMVectorGetX(XMVector3Length(body[static_cast<std::size_t>(holder)].centre - partner[static_cast<std::size_t>(spot)].centre)) -
                            body[static_cast<std::size_t>(holder)].radius - partner[static_cast<std::size_t>(spot)].radius;
                        if (gap < closest) {
                            closest = gap;
                            best = {other, spot};
                        }
                    }
                }
                auto& line = touches[{role, holder}];
                line.resize(static_cast<std::size_t>(looks));
                line[static_cast<std::size_t>(look)] = best;
            }
        }
    }
    for (const auto& [who, line] : touches) {
        for (std::size_t i = 0; i < line.size();) {
            const auto touch = line[i];
            if (touch.other < 0) {
                ++i;
                continue;
            }
            // A run of the same hold, forgiving a single look that slipped.
            std::size_t end = i + 1;
            while (end < line.size() && ((line[end].other == touch.other && line[end].spot == touch.spot) ||
                   (end + 1 < line.size() && line[end + 1].other == touch.other && line[end + 1].spot == touch.spot))) ++end;
            const double start = i * step, length = (end - i) * step;
            i = end;
            if (length < shortest) continue;
            Lock lock;
            lock.role = who.first;
            lock.part = spotInfo(who.second).id;
            lock.other = touch.other;
            lock.otherPart = spotInfo(touch.spot).id;
            lock.start = static_cast<float>(start);
            lock.length = static_cast<float>(length);
            lock.blendIn = lock.blendOut = .2f;
            const bool palms = (touch.spot == spLHand || touch.spot == spRHand) && (who.second == spLHand || who.second == spRHand);
            // A held limb follows the hand that holds it; a hand resting on a trunk, a head or a hip goes to it.
            const bool limb = Fit::armOf(touch.spot) >= 0 || touch.spot == spLFoot || touch.spot == spRFoot || touch.spot == spLAnkle ||
                              touch.spot == spRAnkle || touch.spot == spLCalf || touch.spot == spRCalf;
            lock.mover = limb ? Lock::Mover::second : Lock::Mover::first;
            lock.spacing = .3f;
            // Two hands holding each other are one hold, not two.
            const bool twin = palms && std::any_of(found.begin(), found.end(), [&](const Lock& other) {
                return other.role == lock.other && other.other == lock.role && other.part == lock.otherPart && other.otherPart == lock.part &&
                       other.start < lock.start + lock.length && lock.start < other.start + other.length;
            });
            if (twin) continue;
            lock.label = lang::inEnglish([&] { return describeLock(pack, lock); });  // written into the pack
            found.push_back(std::move(lock));
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const Lock& a, const Lock& b) { return a.start < b.start; });
    return found;
}

}
