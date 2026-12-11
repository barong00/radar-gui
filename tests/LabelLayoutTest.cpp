#include <gtest/gtest.h>

#include <cstddef>

#include "app/LabelLayout.h"

namespace {

constexpr QPointF kCentre{500, 500};
constexpr double kRadius = 450.0;
constexpr QSizeF kSize{56, 32};

std::vector<LabelLayout::Placement> place(LabelLayout& layout,
                                          const std::vector<LabelLayout::Request>& requests) {
    return layout.place(requests, kCentre, kRadius);
}

void expectReadable(const std::vector<LabelLayout::Placement>& placed) {
    constexpr double h = LabelLayout::kSymbolClearancePx;
    for (std::size_t i = 0; i < placed.size(); ++i) {
        for (std::size_t k = 0; k < placed.size(); ++k) {
            if (i == k) {
                continue;
            }
            EXPECT_FALSE(placed[i].rect.intersects(placed[k].rect))
                << "labels " << placed[i].id << " and " << placed[k].id;
            const QRectF symbol(placed[k].anchor - QPointF(h, h), QSizeF(2 * h, 2 * h));
            EXPECT_FALSE(placed[i].rect.intersects(symbol))
                << "label " << placed[i].id << " on symbol " << placed[k].id;
        }
    }
}

}  // namespace

TEST(LabelLayout, LoneLabelUsesDefaultSlotRightOfSymbol) {
    LabelLayout layout;
    const auto p = place(layout, {{1, {500, 500}, kSize}});
    ASSERT_EQ(p.size(), 1u);
    EXPECT_FALSE(p[0].displaced);
    EXPECT_GT(p[0].rect.left(), 500.0);
    EXPECT_DOUBLE_EQ(p[0].rect.center().y(), 500.0);
}

TEST(LabelLayout, FirstRequestKeepsDefaultAndSecondMovesAway) {
    LabelLayout layout;
    const auto p = place(layout, {{7, {500, 500}, kSize}, {3, {502, 530}, kSize}});
    EXPECT_FALSE(p[0].displaced);
    EXPECT_TRUE(p[1].displaced);
    expectReadable(p);
}

TEST(LabelLayout, ClusterIsReadable) {
    // Modelled on five aircraft near the radar in the default scenario.
    LabelLayout layout;
    expectReadable(place(layout, {{10, {545, 540}, kSize},
                                  {11, {560, 478}, kSize},
                                  {2, {521, 502}, kSize},
                                  {6, {556, 492}, kSize},
                                  {9, {541, 521}, kSize}}));
}

TEST(LabelLayout, ConnectorDoesNotRunOverAnotherSymbol) {
    // Label 2 cannot go right (label 1 is there), and the next choice, up and
    // to the right, would draw its connector over symbol 3.
    LabelLayout layout;
    const auto p = place(layout, {{1, {500, 530}, kSize},
                                  {2, {500, 500}, kSize},
                                  {3, {503, 490}, kSize}});
    ASSERT_TRUE(p[1].displaced);
    const QPointF end = p[1].connectorEnd - p[1].anchor;
    EXPECT_FALSE(end.x() > 0.0 && end.y() < 0.0);
}

TEST(LabelLayout, LabelStaysPutAfterTheConflictEnds) {
    LabelLayout layout;
    const auto before = place(layout, {{1, {500, 500}, kSize}, {2, {502, 530}, kSize}});
    ASSERT_TRUE(before[1].displaced);
    const auto after = place(layout, {{1, {700, 300}, kSize}, {2, {502, 530}, kSize}});
    EXPECT_EQ(before[1].rect, after[1].rect);

    layout.reset();
    EXPECT_FALSE(place(layout, {{2, {502, 530}, kSize}})[0].displaced);
}

TEST(LabelLayout, LabelAtTheEdgeStaysInsideTheScope) {
    LabelLayout layout;
    const auto p = place(layout, {{1, {940, 500}, kSize}});
    EXPECT_LT(p[0].rect.right(), 940.0);
}

TEST(LabelLayout, CoincidentTracksStillGetALabelEach) {
    // More labels on one spot than there are free slots: must not fail.
    LabelLayout layout;
    std::vector<LabelLayout::Request> requests;
    for (int id = 1; id <= 60; ++id) {
        requests.push_back({id, {500, 500}, kSize});
    }
    EXPECT_EQ(place(layout, requests).size(), 60u);
}
