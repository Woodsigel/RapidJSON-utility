#include "rapidjs_util/nfa.h"

#include<gmock/gmock.h>

using namespace rapidjson_util::detail;

using ::testing::Eq;
using ::testing::Ne;
using ::testing::UnorderedElementsAre;

TEST(EventSymbolTest, SymbolEqualsConstructedLiteral) {
	EventSymbol s1(EventSymbol::StartObject);
	EventSymbol s2(EventSymbol::key("name"));

	ASSERT_THAT(s1.symbol(), Eq("StartObject"));
	ASSERT_THAT(s2.symbol(), Eq("Key(name)"));
}

TEST(EventSymbolTest, RejectsKeyNotInKeyNameForm) {
	ASSERT_THROW(EventSymbol s("Key("), std::invalid_argument);
}

TEST(EventSymbolTest, RejectsUnknownLiteral) {
	ASSERT_THROW(EventSymbol s("arbitrary"), std::invalid_argument);
}

TEST(EventSymbolTest, IdenticalSymbolsAreEqual) {
	EventSymbol s1(EventSymbol::Bool);
	EventSymbol s2(EventSymbol::Bool);

	ASSERT_THAT(s1, Eq(s2));
}

TEST(EventSymbolTest, SymbolsAreNotEqualWhenDifferent) {
	EventSymbol s1(EventSymbol::Bool);

	ASSERT_THAT(s1, Ne("Int"));
}


class StateTest : public ::testing::Test {
protected:
    using State = StateSpace::StateDescriptor;

};


TEST_F(StateTest, DeadStateIsRecognized) {
    ASSERT_THAT(StateSpace::isDeadState(StateSpace::kDeadState), Eq(true));
}

TEST_F(StateTest, NonDeadStatesAreNotDead) {
    ASSERT_THAT(StateSpace::isDeadState(StateSpace::kDeadState + 1), Eq(false));
}


class TransitionTableTest : public ::testing::Test {
protected:
    TransitionTable transition;
    using State = StateSpace::StateDescriptor;
};

TEST_F(TransitionTableTest, TransitionLeadsToExpectedTarget) {
    transition.addTransition(State{ 1 }, EventSymbol::Null, State{ 2 });
    auto expected = std::make_tuple(State{ 2 }, StateSpace::kDeadState, nullptr);

    auto actual = transition.transitionDestinationOf(State{ 1 }, EventSymbol::Null);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, UnmatchedSymbolReturnsDeadState) {
    transition.addTransition(State{ 1 }, EventSymbol::Null, State{ 2 });
    auto expected = std::make_tuple(StateSpace::kDeadState, StateSpace::kDeadState, nullptr);

    auto actual = transition.transitionDestinationOf(State{ 1 }, EventSymbol::Bool);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, UnaddedStateDefaultsToDeadState) {
    auto expected = std::make_tuple(StateSpace::kDeadState, StateSpace::kDeadState, nullptr);

    auto actual = transition.transitionDestinationOf(State{ 1 }, EventSymbol::Null);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, DeadStateTargetCanBeSetExplicitly) {
    transition.addTransition(State{ 1 }, EventSymbol::Int, StateSpace::kDeadState);
    auto expected = std::make_tuple(StateSpace::kDeadState, StateSpace::kDeadState, nullptr);

    auto actual = transition.transitionDestinationOf(State{ 1 }, EventSymbol::Int);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, LaterAddOverridesEarlierTransition) {
    transition.addTransition(State{ 1 }, EventSymbol::Double, State{ 2 });
    auto expected = std::make_tuple(State{ 3 }, StateSpace::kDeadState, nullptr);

    transition.addTransition(State{ 1 }, EventSymbol::Double, State{ 3 });
    auto actual = transition.transitionDestinationOf(State{ 1 }, EventSymbol::Double);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, EpsilonTransitionLeadsToExpectedTargets) {
    transition.addTransition(State{ 1 }, EventSymbol::Epsilon, State{ 5 }, State{ 11 });
    auto expected = std::make_tuple(State{ 5 }, State{ 11 }, nullptr);

    auto actual = transition.transitionDestinationOf(State{ 1 }, EventSymbol::Epsilon);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, TransitionToSameStatesIsAllowed) {
    transition.addTransition(State{ 1 }, EventSymbol::Epsilon, State{ 2 }, State{ 2 });
    auto expected = std::make_tuple(State{ 2 }, State{ 2 }, nullptr);

    auto actual = transition.transitionDestinationOf(State{ 1 }, EventSymbol::Epsilon);

    ASSERT_THAT(actual, Eq(expected));
}

TEST_F(TransitionTableTest, MergeAddsOtherTransitions) {
    transition.addTransition(State{ 1 }, EventSymbol::Null, State{ 2 });

    TransitionTable other;
    other.addTransition(State{ 3 }, EventSymbol::Bool, State{ 4 });

    transition.merge(other);

    ASSERT_THAT(transition.transitionDestinationOf(State{ 1 }, EventSymbol::Null),
        Eq(std::make_tuple(State{ 2 }, StateSpace::kDeadState, nullptr)));
    ASSERT_THAT(transition.transitionDestinationOf(State{ 3 }, EventSymbol::Bool),
        Eq(std::make_tuple(State{ 4 }, StateSpace::kDeadState, nullptr)));
}

TEST_F(TransitionTableTest, CallbackMatchDoesNotThrow) {
    EventSymbol s(EventSymbol::Int);
    EventCallback cb([](int) {});

    auto from = StateSpace::allocDescriptor();
    auto to1 = StateSpace::allocDescriptor();

    ASSERT_NO_THROW(transition.addTransition(from, s, to1, cb));
}

TEST_F(TransitionTableTest, CallbackMismatchThrows) {
    EventSymbol s(EventSymbol::Int);
    EventCallback cb([](std::string_view) {});

    auto from = StateSpace::allocDescriptor();
    auto to = StateSpace::allocDescriptor();

    ASSERT_THROW(
        transition.addTransition(from, s, to, cb),
        std::invalid_argument
    );
}

TEST_F(TransitionTableTest, ReturnAcceptedEventsOfState) {
    transition.addTransition(State{ 5 }, EventSymbol::Null, State{ 2 });
    transition.addTransition(State{ 5 }, EventSymbol::Epsilon, State{ 1 });
    std::set<EventSymbol> expect = { EventSymbol::Null, EventSymbol::Epsilon };

    auto actual = transition.acceptEventsOf(State{ 5 });

    ASSERT_THAT(actual, Eq(expect));
}

TEST_F(TransitionTableTest, ReturnEmptyAcceptedEventsForUnknownState) {
    State unknownState = 2;
    std::set<EventSymbol> expect = {};

    auto actual = transition.acceptEventsOf(State{ unknownState });

    ASSERT_THAT(actual, Eq(expect));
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

TEST_F(FragmentTest, MatchingEventDoesNotHalt) {
    ASSERT_THAT(f1.isHalted(), Eq(false));

    f1.StartObject();

    ASSERT_THAT(f1.isHalted(), Eq(false));
}

TEST_F(FragmentTest, PreviewReturnsCorrectNextEvents) {
    auto events = f1.lookahead();

    ASSERT_THAT(events, UnorderedElementsAre(EventSymbol::StartObject));
}

TEST_F(FragmentTest, EventAfterExhaustionHalts) {
    f1.StartObject();
    ASSERT_THAT(f1.isHalted(), Eq(false));

    f1.Int(1);

    ASSERT_THAT(f1.isHalted(), Eq(true));
}

TEST_F(FragmentTest, NonMatchingEventHaltsFragment) {
    ASSERT_THAT(f1.isHalted(), Eq(false));

    f1.Double(6.4);

    ASSERT_THAT(f1.isHalted(), Eq(true));
}

TEST_F(FragmentTest, InvokedCallbackIfMatch) {
    bool matched = false;
    f1.onMatch([&matched]() { matched = true; });

    f1.StartObject();

    ASSERT_THAT(matched, Eq(true));
}

TEST_F(FragmentTest, ConcatChainsEventSequences) {
    auto f = f1 + f2;

    f.StartObject();
    f.Int(1);

    ASSERT_THAT(f.isHalted(), Eq(false));
}

TEST_F(FragmentTest, CallbackReceivesEventArgument) {
    int received = 0;
    EventCallback cb([&received](int d) {received = d; });
    Fragment f(EventSymbol::Int, cb);
     
    f.Int(8);

    ASSERT_THAT(received, Eq(8));
}

TEST_F(FragmentTest, ConcatRequiresFullEventSequence) {
    auto f = f1 + f2;

    f.StartObject();
    ASSERT_THAT(f.isAccepting(), Eq(false));
    f.Int(1);
    ASSERT_THAT(f.isAccepting(), Eq(true));
}

TEST_F(FragmentTest, ConcatChainsCallbacks) {
    auto expect = "StartObject Int(100) EndObject(1) ";
    auto f = f1 + f2 + f3;
    log.clear();

    f.StartObject();
    f.Int(100);
    f.EndObject(1);

    ASSERT_THAT(log, Eq(expect));
}

TEST_F(FragmentTest, UnionAllowsBothPaths) {
    auto f = f1 | f2;

    f.StartObject();
    ASSERT_THAT(f.isAccepting(), Eq(true));

    f.reset();

    f.Int(1);
    ASSERT_THAT(f.isAccepting(), Eq(true));
}

TEST_F(FragmentTest, MergePreviewNextEventsAfterUnion) {
    auto f = f1 | f2;

    auto events = f.lookahead();

    ASSERT_THAT(events, UnorderedElementsAre(EventSymbol::StartObject, EventSymbol::Int));
}

TEST_F(FragmentTest, UnionMergesTransitionActions) {
    auto f = f1 | f2;

    f.StartObject();
    ASSERT_THAT(log, Eq("StartObject "));

    log.clear();
    f.reset();

    f.Int(0);
    ASSERT_THAT(log, Eq("Int(0) "));
}

TEST_F(FragmentTest, StarAllowsRepeatedPaths) {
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

TEST_F(FragmentTest, StarChainsCallbacks) {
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

TEST_F(FragmentTest, StarAcceptsZeroRepetitions) {
    auto f = f1 + f2 + f3;
    ASSERT_THAT(f.isAccepting(), Eq(false));

    auto ff = f.star();
    ASSERT_THAT(ff.isAccepting(), Eq(true));
}

TEST_F(FragmentTest, AllRegexOperatorsIntegrated) {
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
