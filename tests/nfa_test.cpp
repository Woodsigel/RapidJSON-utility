#include "rapidjs_util/nfa.h"

#include<gmock/gmock.h>

using namespace rapidjson_util::detail;

using ::testing::Eq;
using ::testing::Ne;
using ::testing::UnorderedElementsAre;
using ::testing::IsEmpty;

TEST(EventSymbolTest, ShouldEqualConstructedLiteral) {
	EventSymbol s1(EventSymbol::StartObject);
	EventSymbol s2(EventSymbol::key("name"));

	ASSERT_THAT(s1.symbol(), Eq("StartObject"));
	ASSERT_THAT(s2.symbol(), Eq("Key(name)"));
}

TEST(EventSymbolTest, ShouldRejectKeyNotInKeyNameForm) {
	ASSERT_THROW(EventSymbol s("Key("), std::invalid_argument);
}

TEST(EventSymbolTest, ShouldRejectUnknownLiteral) {
	ASSERT_THROW(EventSymbol s("arbitrary"), std::invalid_argument);
}

TEST(EventSymbolTest, ShouldBeEqualWhenIdentical) {
	EventSymbol s1(EventSymbol::Bool);
	EventSymbol s2(EventSymbol::Bool);

	ASSERT_THAT(s1, Eq(s2));
}

TEST(EventSymbolTest, ShouldDifferWhenDifferent) {
	EventSymbol s1(EventSymbol::Bool);

	ASSERT_THAT(s1, Ne("Int"));
}


class StateTest : public ::testing::Test {
protected:
    using State = StateSpace::StateDescriptor;

};


TEST_F(StateTest, DeadStateShouldBeRecognized) {
    ASSERT_THAT(StateSpace::isDeadState(StateSpace::kDeadState), Eq(true));
}

TEST_F(StateTest, NonDeadStatesShouldNotBeDead) {
    ASSERT_THAT(StateSpace::isDeadState(StateSpace::kDeadState + 1), Eq(false));
}


class TransitionTableTest : public ::testing::Test {
protected:
    TransitionTable transition;
    using State = StateSpace::StateDescriptor;
    const State dead = StateSpace::kDeadState;
};

TEST_F(TransitionTableTest, GivenAddedTransition_WhenQueried_ThenReturnsTarget) {
    auto from = State{ 1 };
    auto sym = EventSymbol::Null;
    auto to1 = State{ 2 };
    std::tuple<State, State, EventCallback> expected = { to1, dead, nullptr };
    transition.addTransition(from, sym, to1);

    auto actual = transition.transitionDestinationOf(from, sym);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, GivenNoTransition_WhenQueried_ThenReturnsDead) {
    auto from = State{ 9 };
    auto to1 = State{ 100 };
    const auto registeredSymbol = EventSymbol::Int;
    const auto queriedSymbol = EventSymbol::Bool;
    std::tuple<State, State, EventCallback> expected = { dead, dead, nullptr };
    transition.addTransition(from, registeredSymbol, to1);

    auto actual = transition.transitionDestinationOf(from, queriedSymbol);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, GivenUnaddedState_WhenQueried_ThenDefaultsToDead) {
    std::tuple<State, State, EventCallback> expected = { dead, dead, nullptr };
    auto unadded = State{ 777 };
    auto sym = EventSymbol::Double;

    auto actual = transition.transitionDestinationOf(unadded, sym);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, GivenExplicitDeadTarget_WhenQueried_ThenReturnsDead) {
    auto from = State{ 25 };
    auto sym = EventSymbol::Int;
    std::tuple<State, State, EventCallback> expected = { dead, dead, nullptr };
    transition.addTransition(from, sym, dead);

    auto actual = transition.transitionDestinationOf(from, sym);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, GivenDuplicateAdd_WhenQueried_ThenLatestWins) {
    auto from = State{ 377 };
    auto sym = EventSymbol::Int64;
    const auto overwrittenTarget = State{ 623 };
    const auto latestTarget = State{ 9 };
    std::tuple<State, State, EventCallback> expected = { latestTarget, dead, nullptr };

    transition.addTransition(from, sym, overwrittenTarget);
    transition.addTransition(from, sym, latestTarget);

    auto actual = transition.transitionDestinationOf(from, sym);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, GivenEpsilonTransition_WhenQueried_ThenReturnsTargets) {
    auto from = State{ 914 };
    auto sym = EventSymbol::Epsilon;
    auto to1 = State{ 1000 };
    auto to2 = State{ 2000 };
    std::tuple<State, State, EventCallback> expected = { to1, to2, nullptr };
    transition.addTransition(from, sym, to1, to2);

    auto actual = transition.transitionDestinationOf(from, sym);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, GivenSameStateTransition_WhenAdded_ThenAllowed) {
    auto from = State{ 100 };
    auto sym = EventSymbol::Epsilon;
    auto to = State{ 200 };
    std::tuple<State, State, EventCallback> expected = { to, to, nullptr };
    transition.addTransition(from, sym, to, to);

    auto actual = transition.transitionDestinationOf(from, sym);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, GivenOtherTransitions_WhenMerged_ThenBothPresent) {
    auto from1 = State{ 645 };
    auto sym1 = EventSymbol::Double;
    auto to1 = State{ 1277 };

    transition.addTransition(from1, sym1, to1);

    auto from2 = State{ 2345 };
    auto sym2 = EventSymbol::Double;
    auto to2 = State{ 1344 };

    TransitionTable other;
    other.addTransition(from2, sym2, to2);

    transition.merge(other);

    ASSERT_THAT(transition.transitionDestinationOf(from1, sym1),
        Eq(std::make_tuple(to1, dead, nullptr)));
    ASSERT_THAT(transition.transitionDestinationOf(from2, sym2),
        Eq(std::make_tuple(to2, dead, nullptr)));
}

TEST_F(TransitionTableTest, GivenMatchingCallback_WhenAdded_ThenNoThrow) {
    EventSymbol s(EventSymbol::Int);
    EventCallback cb([](int) {});

    auto from = StateSpace::allocDescriptor();
    auto to1 = StateSpace::allocDescriptor();

    ASSERT_NO_THROW(transition.addTransition(from, s, to1, cb));
}

TEST_F(TransitionTableTest, GivenMismatchedCallback_WhenAdded_ThenThrows) {
    EventSymbol s(EventSymbol::Int);
    EventCallback cb([](std::string_view) {}); // Should match [](int) {}

    auto from = StateSpace::allocDescriptor();
    auto to = StateSpace::allocDescriptor();

    ASSERT_THROW(
        transition.addTransition(from, s, to, cb),
        std::invalid_argument
    );
}

TEST_F(TransitionTableTest, ReturnAcceptedEventsOfState) {
    auto from = State{ 645 };
    auto sym1 = EventSymbol::Double;
    auto to1 = State{ 1277 };
    transition.addTransition(from, sym1, to1);

    auto sym2 = EventSymbol::Epsilon;
    auto to2 = State{ 1344 };
    transition.addTransition(from, sym2, to2);

    std::set<EventSymbol> expect = { sym1, sym2 };

    auto actual = transition.acceptEventsOf(from);

    ASSERT_THAT(actual, Eq(expect));
}

TEST_F(TransitionTableTest, ReturnEmptyAcceptedEventsForUnknownState) {
    auto unknownState = State{ 2 };
   
    auto actual = transition.acceptEventsOf(unknownState);

    ASSERT_THAT(actual, IsEmpty());
}

TEST(EpsilonClosureTest, SelfIncluded) {
    auto self = StateSpace::StateDescriptor{ 1 };
    TransitionTable t;

    auto closure = EpsilonClosureOf(self, t);

    ASSERT_THAT(closure, UnorderedElementsAre(self));
}

TEST(EpsilonClosureTest, FollowsEpsilonTransitionChain) {
    auto s1 = StateSpace::StateDescriptor{ 1 };
    auto s2 = StateSpace::StateDescriptor{ 2 };
    auto s3 = StateSpace::StateDescriptor{ 3 };
    auto s4 = StateSpace::StateDescriptor{ 4 };
    TransitionTable t;

    t.addTransition(s1, EventSymbol::Epsilon, StateSpace::kDeadState, s2);
    t.addTransition(s2, EventSymbol::Epsilon, s3, s4);

    auto closure = EpsilonClosureOf(s1, t);

    ASSERT_THAT(closure, UnorderedElementsAre(s1, s2, s3, s4));
}


class FragmentTest : public ::testing::Test {
protected:
    std::string log;

    std::function<void()> cb1 = [this]() { log += "StartObject "; };
    std::function<void(int i)> cb2 = [this](int i) { log = log + "Int(" + std::to_string(i) + ") "; };
    std::function<void(uint64_t)> cb3 = [this](uint64_t i) { log += "EndObject(" + std::to_string(i) + ") "; };

    Fragment f1{ EventSymbol::StartObject, cb1 };
    Fragment f2{ EventSymbol::Int, cb2 };
    Fragment f3{ EventSymbol::EndObject, cb3 };
};

TEST_F(FragmentTest, ShouldNotHaltOnMatchingEvent) {
    ASSERT_THAT(f1.isHalted(), Eq(false));

    f1.StartObject();

    ASSERT_THAT(f1.isHalted(), Eq(false));
}

TEST_F(FragmentTest, LookaheadShouldReturnCorrectNextEvents) {
    auto events = f1.lookahead();

    ASSERT_THAT(events, UnorderedElementsAre(EventSymbol::StartObject));
}

TEST_F(FragmentTest, ShouldHaltWhenEventFiresAfterExhaustion) {
    f1.StartObject();
    ASSERT_THAT(f1.isHalted(), Eq(false));

    f1.Int(1);

    ASSERT_THAT(f1.isHalted(), Eq(true));
}

TEST_F(FragmentTest, ShouldHaltOnNonMatchingEvent) {
    ASSERT_THAT(f1.isHalted(), Eq(false));

    f1.Double(6.4);

    ASSERT_THAT(f1.isHalted(), Eq(true));
}

TEST_F(FragmentTest, ShouldInvokeCallbackWhenEventMatches) {
    bool matched = false;
    f1.onMatch([&matched]() { matched = true; });

    f1.StartObject();

    ASSERT_THAT(matched, Eq(true));
}

TEST_F(FragmentTest, ShouldPassEventArgumentToCallback) {
    int received = 0;
    EventCallback cb([&received](int d) {received = d; });
    Fragment f(EventSymbol::Int, cb);
     
    f.Int(8);

    ASSERT_THAT(received, Eq(8));
}

TEST_F(FragmentTest, ShouldRequireFullSequenceWhenConcatenated) {
    auto f = f1 + f2;

    f.StartObject();
    ASSERT_THAT(f.isAccepting(), Eq(false));
    f.Int(1);
    ASSERT_THAT(f.isAccepting(), Eq(true));
}

TEST_F(FragmentTest, ShouldChainCallbacksWhenConcatenated) {
    auto expect = "StartObject Int(100) EndObject(1) ";
    auto f = f1 + f2 + f3;
    log.clear();

    f.StartObject();
    f.Int(100);
    f.EndObject(1);

    ASSERT_THAT(log, Eq(expect));
}

TEST_F(FragmentTest, ShouldAcceptEitherPathWhenUnioned) {
    auto f = f1 | f2;

    f.StartObject();
    ASSERT_THAT(f.isAccepting(), Eq(true));

    f.reset();

    f.Int(1);
    ASSERT_THAT(f.isAccepting(), Eq(true));
}

TEST_F(FragmentTest, ShouldMergeLookaheadEventsWhenUnioned) {
    auto f = f1 | f2;

    auto events = f.lookahead();

    ASSERT_THAT(events, UnorderedElementsAre(EventSymbol::StartObject, EventSymbol::Int));
}

TEST_F(FragmentTest, ShouldMergeActionsWhenUnioned) {
    auto f = f1 | f2;

    f.StartObject();
    ASSERT_THAT(log, Eq("StartObject "));

    log.clear();
    f.reset();

    f.Int(0);
    ASSERT_THAT(log, Eq("Int(0) "));
}

TEST_F(FragmentTest, ShouldAllowRepeatedPathsWhenStarred) {
    auto f = f1 + f2 + f3;
    auto ff = f.star();

    ff.StartObject();
    ff.Int(0);
    ff.EndObject(1);
    ASSERT_THAT(ff.isAccepting(), Eq(true));

    ff.StartObject();
    ff.Int(1);
    ff.EndObject(1);
    ASSERT_THAT(ff.isAccepting(), Eq(true));
}

TEST_F(FragmentTest, ShouldChainCallbacksWhenStarred) {
    auto expect = "StartObject Int(99) EndObject(1) StartObject Int(5) EndObject(1) ";
    auto f = f1 + f2 + f3;
    auto ff = f.star();

    ff.StartObject();
    ff.Int(99);
    ff.EndObject(1);

    ff.StartObject();
    ff.Int(5);
    ff.EndObject(1);

    ASSERT_THAT(log, Eq(expect));
}

TEST_F(FragmentTest, ShouldAcceptZeroRepetitionsWhenStarred) {
    auto f = f1 + f2 + f3;
    ASSERT_THAT(f.isAccepting(), Eq(false));

    auto ff = f.star();
    ASSERT_THAT(ff.isAccepting(), Eq(true));
}

TEST_F(FragmentTest, ShouldHandleAllRegexOperatorsTogether) {
    auto expect = "StartObject EndObject(8) Int(37) EndObject(10) ";
    auto f = (f1 | f2) + f3;

    auto ff = f.star();
    ASSERT_THAT(ff.isAccepting(), Eq(true));

    ff.StartObject();
    ff.EndObject(8);

    ASSERT_THAT(ff.isAccepting(), Eq(true));

    ff.Int(37);
    ff.EndObject(10);
    ASSERT_THAT(ff.isAccepting(), Eq(true));

    ff.EndObject(33);
    ASSERT_THAT(ff.isAccepting(), Eq(false));
    ASSERT_THAT(ff.isHalted(), Eq(true));
    ASSERT_THAT(log, Eq(expect));
}