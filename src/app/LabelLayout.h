#pragma once

#include <QPointF>
#include <QRectF>
#include <QSizeF>

#include <map>
#include <vector>

// Places track data blocks so that they do not cover each other or other
// track symbols.
//
// Greedy: labels are placed in the order given (most important first), each
// in the first free slot around its symbol. A label keeps its slot from the
// previous frame for as long as that slot is free, because a label that
// jumps around is harder to read than one in an unusual place.
//
// Needs only QtCore value types, so it is unit tested without a display.
class LabelLayout {
public:
    struct Request {
        int id{0};
        QPointF anchor;  // centre of the track symbol
        QSizeF size;     // of the text block
    };
    struct Placement {
        int id{0};
        QPointF anchor;
        QRectF rect;
        QPointF connectorEnd;   // point of the label nearest to the symbol
        bool displaced{false};  // not in the default slot: draw a connector
    };

    // Half the side of the square kept free around every symbol.
    static constexpr double kSymbolClearancePx = 12.0;

    // `requests` in priority order. Labels are kept inside the circle given
    // by `centre` and `radius` where possible.
    std::vector<Placement> place(const std::vector<Request>& requests, QPointF centre,
                                 double radius);

    // Forget previous slots, e.g. when the range scale changes.
    void reset() { previousSlot_.clear(); }

private:
    std::map<int, int> previousSlot_;  // id -> slot index
};
