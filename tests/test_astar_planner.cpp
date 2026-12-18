#include "autosimx/planning/AStarPlanner.hpp"
#include "autosimx/world/RoadGraph.hpp"

#include <gtest/gtest.h>

#include <vector>

namespace {

using autosimx::planning::AStarPlanner;
using autosimx::world::NodeId;
using autosimx::world::RoadGraph;

TEST(AStarPlannerTest, FindsShortestValidPath) {
    RoadGraph graph;
    const NodeId a = graph.addNode("A", 0.0, 0.0);
    const NodeId b = graph.addNode("B", 10.0, 0.0);
    const NodeId c = graph.addNode("C", 10.0, 10.0);
    const NodeId d = graph.addNode("D", 0.0, 30.0); // long detour

    graph.addDirectedEdge(a, b); // 10
    graph.addDirectedEdge(b, c); // 10 -> total 20
    graph.addDirectedEdge(a, d); // 30
    graph.addDirectedEdge(d, c); // ~22.36 -> total ~52.36

    AStarPlanner planner;
    const auto route = planner.plan(graph, a, c);

    ASSERT_TRUE(route.found);
    EXPECT_EQ(route.nodeIds, (std::vector<NodeId>{a, b, c}));
    EXPECT_EQ(route.waypoints.size(), 3U);
    EXPECT_NEAR(route.totalDistance, 20.0, 1e-9);
}

TEST(AStarPlannerTest, RejectsUnreachableDestination) {
    RoadGraph graph;
    const NodeId a = graph.addNode("A", 0.0, 0.0);
    const NodeId b = graph.addNode("B", 20.0, 0.0);
    const NodeId c = graph.addNode("C", 40.0, 0.0); // one-way source only

    graph.addBidirectionalEdge(a, b);
    graph.addDirectedEdge(c, b); // c -> b only, no path a -> c

    AStarPlanner planner;
    const auto route = planner.plan(graph, a, c);

    EXPECT_FALSE(route.found);
    EXPECT_TRUE(route.nodeIds.empty());
    EXPECT_TRUE(route.waypoints.empty());
    EXPECT_FALSE(route.errorMessage.empty());
}

TEST(AStarPlannerTest, HandlesSameStartAndGoal) {
    RoadGraph graph = RoadGraph::createDefaultNetwork();
    AStarPlanner planner;

    const auto route = planner.plan(graph, 1, 1);

    ASSERT_TRUE(route.found);
    EXPECT_EQ(route.nodeIds, (std::vector<NodeId>{1}));
    EXPECT_EQ(route.waypoints.size(), 1U);
    EXPECT_DOUBLE_EQ(route.totalDistance, 0.0);
}

TEST(AStarPlannerTest, RejectsInvalidNodeIds) {
    RoadGraph graph = RoadGraph::createDefaultNetwork();
    AStarPlanner planner;

    const auto route = planner.plan(graph, 0, 9999);
    EXPECT_FALSE(route.found);
    EXPECT_FALSE(route.errorMessage.empty());
}

} // namespace
