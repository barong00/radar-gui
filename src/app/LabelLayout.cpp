#include "app/LabelLayout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace {

struct Direction {
    double x;
    double y;
};

// Order of preference: right of the symbol (the default), then around it.
constexpr std::array<Direction, 8> kDirections{
    {{1, 0}, {1, -1}, {1, 1}, {-1, 0}, {-1, -1}, {-1, 1}, {0, -1}, {0, 1}}};
// Every direction is tried close to the symbol before moving further out.
constexpr std::array<double, 4> kExtraDistancePx{0.0, 16.0, 36.0, 60.0};
constexpr int kSlotCount = static_cast<int>(kDirections.size() * kExtraDistancePx.size());

// When no slot is free, move only if it is clearly better than staying.
constexpr double kMoveBenefit = 0.5;
constexpr double kFreeCost = 1e-6;

// Own label: leave room for the alert ring around the symbol.
constexpr double kLabelGapPx = LabelLayout::kSymbolClearancePx + 4.0;

// A connector that runs over another symbol suggests the wrong track. Worth
// avoiding, but less bad than covered text (costs are areas in px^2).
constexpr double kCrossingCost = 20.0;
constexpr double kCrossingDistancePx = 8.0;

QRectF slotRect(const LabelLayout::Request& r, int slot) {
    const auto index = static_cast<std::size_t>(slot);
    const Direction d = kDirections[index % kDirections.size()];
    const double gap = kLabelGapPx + kExtraDistancePx[index / kDirections.size()];
    const QPointF centre = r.anchor + QPointF(d.x * (gap + r.size.width() / 2.0),
                                              d.y * (gap + r.size.height() / 2.0));
    return {centre.x() - r.size.width() / 2.0, centre.y() - r.size.height() / 2.0,
            r.size.width(), r.size.height()};
}

QPointF nearestPoint(const QRectF& r, QPointF p) {
    return {std::clamp(p.x(), r.left(), r.right()), std::clamp(p.y(), r.top(), r.bottom())};
}

double distanceToSegment(QPointF p, QPointF a, QPointF b) {
    const QPointF ab = b - a;
    const double length2 = QPointF::dotProduct(ab, ab);
    const double t =
        length2 > 0.0 ? std::clamp(QPointF::dotProduct(p - a, ab) / length2, 0.0, 1.0) : 0.0;
    const QPointF d = p - (a + ab * t);
    return std::hypot(d.x(), d.y());
}

double overlapArea(const QRectF& a, const QRectF& b) {
    const QRectF i = a.intersected(b);
    return i.isEmpty() ? 0.0 : i.width() * i.height();
}

// 0 if the whole label is inside the scope, up to its full area if outside.
double outsideCost(const QRectF& r, QPointF centre, double radius) {
    int outside = 0;
    for (const QPointF& corner : {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()}) {
        const QPointF d = corner - centre;
        outside += std::hypot(d.x(), d.y()) > radius ? 1 : 0;
    }
    return r.width() * r.height() * outside / 4.0;
}

}  // namespace

std::vector<LabelLayout::Placement> LabelLayout::place(const std::vector<Request>& requests,
                                                       QPointF centre, double radius) {
    std::vector<Placement> placed;
    placed.reserve(requests.size());
    std::map<int, int> nextSlots;

    for (const Request& r : requests) {
        const auto cost = [&](int slot) {
            const QRectF rect = slotRect(r, slot);
            const QPointF end = nearestPoint(rect, r.anchor);
            double c = outsideCost(rect, centre, radius);
            for (const Placement& p : placed) {
                c += overlapArea(rect, p.rect);
            }
            for (const Request& other : requests) {
                if (other.id != r.id) {
                    constexpr double h = kSymbolClearancePx;
                    c += overlapArea(rect, {other.anchor.x() - h, other.anchor.y() - h, 2 * h,
                                            2 * h});
                    if (slot != 0 &&
                        distanceToSegment(other.anchor, r.anchor, end) < kCrossingDistancePx) {
                        c += kCrossingCost;
                    }
                }
            }
            return c;
        };

        const auto previous = previousSlot_.find(r.id);
        int best = previous != previousSlot_.end() ? previous->second : 0;
        const double currentCost = cost(best);
        if (currentCost > kFreeCost) {
            double bestCost = currentCost * kMoveBenefit;
            for (int slot = 0; slot < kSlotCount && bestCost > kFreeCost; ++slot) {
                const double c = cost(slot);
                if (c < bestCost) {
                    best = slot;
                    bestCost = c;
                }
            }
        }
        nextSlots[r.id] = best;
        const QRectF rect = slotRect(r, best);
        placed.push_back({r.id, r.anchor, rect, nearestPoint(rect, r.anchor), best != 0});
    }

    previousSlot_ = std::move(nextSlots);  // also forgets tracks that are gone
    return placed;
}
