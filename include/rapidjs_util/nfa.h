// Copyright (C) 2025-2026 Liu Wu. All rights reserved.
//
// Licensed under the zlib License (the "License"); you may not use this file except
// in compliance with the License. You may obtain a copy of the License at
//
// http://opensource.org/licenses/Zlib
//
// This software is provided 'as-is', without any express or implied
// warranty. In no event will the authors be held liable for any damages
// arising from the use of this software.


#pragma once

#include <cassert>
#include <string>
#include <stdexcept>
#include <set>
#include <memory>
#include <atomic>
#include <map>
#include <stack>
#include <functional>
#include <mutex>

#include "rapidjs_util/preprocessor.h"

namespace rapidjson_util {

namespace detail {


enum class CbArgKind {
    None,
    Bool,
    Int,
    Uint,
    Int64,
    Uint64,
    Double,
    String,
    Empty
};

inline const char* cbArgKind2Str(CbArgKind k) {
    switch (k) {
    case CbArgKind::None: return "None";
    case CbArgKind::Bool:         return "boolArgFunc";
    case CbArgKind::Int:          return "intArgFunc";
    case CbArgKind::Uint:         return "uintArgFunc";
    case CbArgKind::Int64:        return "int64ArgFunc";
    case CbArgKind::Uint64:       return "uint64ArgFunc";
    case CbArgKind::Double:       return "doubleArgFunc";
    case CbArgKind::String:       return "stringViewArgFunc";
    case CbArgKind::Empty:        return "emptyArgFunc";
    }
    return "Unknown";
}

/**
 * @brief An NFA event symbol.
 *
 * An EventSymbol is either one of the fixed literals (StartObject, EndObject,
 * Null, Bool, Int, Uint, Int64, Uint64, Double, String) or a key of the form
 * "Key(name)". 
 */
class EventSymbol {
public:
    static constexpr std::string_view StartObject = "StartObject";
    static constexpr std::string_view EndObject = "EndObject";
    static constexpr std::string_view StartArray = "StartArray";
    static constexpr std::string_view EndArray = "EndArray";
    static constexpr std::string_view Null = "Null";
    static constexpr std::string_view Bool = "Bool";
    static constexpr std::string_view Int = "Int";
    static constexpr std::string_view Uint = "Uint";
    static constexpr std::string_view Int64 = "Int64";
    static constexpr std::string_view Uint64 = "Uint64";
    static constexpr std::string_view Double = "Double";
    static constexpr std::string_view String = "String";
    static constexpr std::string_view Epsilon = "Epsilon";


    static EventSymbol key(std::string_view name) {
        return EventSymbol(std::string("Key(") + std::string(name) + ")");
    }

    /**
     * @brief Constructs an EventSymbol from its textual form.
     * @param s Either a known literal or "Key(name)".
     * @throws std::invalid_argument If s is empty, malformed key, or unknown.
     */
    EventSymbol(std::string_view s) {
        if (s.empty())
            throw std::invalid_argument("empty symbol");

        if (s[0] == 'K') {
            if (!isValidKeyLiteralForm(s))
                throw std::invalid_argument("bad Key(...) format");
        }
        else if (!isValidKnownLiteral(s)) {
            throw std::invalid_argument(
                "unknown symbol: " + std::string(s));
        }

        symbol_ = s;
    }

    /// Expected callback argument kind for the current symbol.
    CbArgKind expectCallbackArg() const {
        if (isValidKeyLiteralForm(symbol()))
            return CbArgKind::String;

        auto it = kSymbolToFuncKind.find(symbol());
        assert(it != kSymbolToFuncKind.end());

        return it->second;
    }

    // Whether the current symbol is of "Key(name)" form.
    const bool isKeySymbol() const {
        return isValidKeyLiteralForm(symbol_);
    }

    /// Extract the name from a "Key(name)" symbol.
    std::string getKeyName() {
        assert(isKeySymbol());

        constexpr std::string_view prefix = "Key(";
        constexpr std::string_view suffix = ")";

        return symbol_.substr(prefix.size(), symbol_.size() - prefix.size() - suffix.size());
    }

    const std::string& symbol() const { return symbol_; }

    bool operator==(const EventSymbol& other) const {
        return symbol_ == other.symbol_;
    }

    bool operator!=(const EventSymbol& other) const {
        return !(*this == other);
    }

    bool operator==(std::string_view s) const {
        return symbol_ == s;
    }

    bool operator!=(std::string_view s) const {
        return !(*this == s);
    }

    bool operator<(const EventSymbol& other) const {
        return symbol_ < other.symbol_;
    }

private:
    bool isValidKeyLiteralForm(std::string_view s) const {
        // Accept only the canonical "Key(name)" form.
        return s.size() >= 5 &&
            s.compare(0, 4, "Key(") == 0 &&
            s.back() == ')';
    }

    bool isValidKnownLiteral(std::string_view s) const {
        return kKnownLiterals.find(s) != kKnownLiterals.end();
    }

    static inline const std::set<std::string_view> kKnownLiterals = {
        StartObject, EndObject, StartArray, EndArray,
        Null, Bool, Int, Uint, Int64, Uint64,
        Double, String, Epsilon
    };

    static inline const std::map<std::string_view, CbArgKind>
        kSymbolToFuncKind = {
            { StartObject, CbArgKind::Empty    },
            { EndObject,   CbArgKind::Uint64   },
            { StartArray,  CbArgKind::Empty    },
            { EndArray,    CbArgKind::Uint64   },
            { Null,        CbArgKind::Empty    },
            { Bool,        CbArgKind::Bool     },
            { Int,         CbArgKind::Int      },
            { Uint,        CbArgKind::Uint     },
            { Int64,       CbArgKind::Int64    },
            { Uint64,      CbArgKind::Uint64   },
            { Double,      CbArgKind::Double   },
            { String,      CbArgKind::String   },
            { Epsilon,     CbArgKind::Empty    },
    };

    std::string symbol_;
};


/**
 * @brief Thin wrapper around std::function for handling typed event callbacks.
 *
 * Wraps callbacks of various argument types (bool, int, double, string, ...)
 * and remembers which argument kind it was constructed with.
 */
class EventCallback {
public:
    // Callback with exactly one argument
    template <typename F,
        std::enable_if_t<
            function_argument_count_v<F> == 1, int> = 0>
    EventCallback(F&& f)
    {
        using Arg0 = typename function_argument_t<F, 0>;
        static_assert(isAllowedCbArgv<Arg0>(),
            "Unsupported callback argument type. "
            "Allowed types are: bool, int, unsigned, int64_t, uint64_t, "
            "double, and std::string_view.");

        using Signature = typename function_traits<F>::function_type;

        handler = std::make_shared<EventCbHandlerImpl<Signature>>(
            std::forward<F>(f));
        argKind_ = deduceFirstKind<Arg0>();
    }

    // Callback with no arguments
    template <typename F,
        std::enable_if_t<
            function_argument_count_v<F> == 0, long> = 0>
    EventCallback(F&& f)
    {
        using Signature = typename function_traits<F>::function_type;

        handler = std::make_shared<EventCbHandlerImpl<Signature>>(
            std::forward<F>(f));
        argKind_ = CbArgKind::Empty;
    }

    EventCallback() 
        : handler(nullptr) {}

    EventCallback(std::nullptr_t)
        : handler(nullptr) {}

    void operator()(bool b)       { assert(handler); handler->operator()(b); }
    void operator()(int i)        { assert(handler); handler->operator()(i); }
    void operator()(unsigned u)   { assert(handler); handler->operator()(u); }
    void operator()(int64_t i64)  { assert(handler); handler->operator()(i64); }
    void operator()(uint64_t u64) { assert(handler); handler->operator()(u64); }
    void operator()(double d)     { assert(handler); handler->operator()(d); }
    void operator()(std::string_view sv) { assert(handler); handler->operator()(sv); }
    void operator()()                    { assert(handler); handler->operator()(); }
    bool operator==(std::nullptr_t ptr)   { return handler == nullptr; }
    bool operator!=(std::nullptr_t) const { return !(handler == nullptr); }
    bool operator==(const EventCallback& rhs) const { return argKind() == rhs.argKind(); }
    explicit operator bool() const { return (handler!=nullptr) && handler->operator bool(); }
    CbArgKind argKind() const      { return argKind_; }

private:
    template<typename F, bool HasArg = (function_traits<F>::arity > 0)>
    struct FirstArgOf {
        using Type = void;
    };

    template<typename F>
    struct FirstArgOf<F, true> {
        using Type = typename function_traits<F>::template arg<0>::type;
    };

    class EventCbHandler {
    public:
        virtual ~EventCbHandler() = default;

        virtual void operator()(bool b) = 0;
        virtual void operator()(int i) = 0;
        virtual void operator()(unsigned u) = 0;
        virtual void operator()(int64_t i64) = 0;
        virtual void operator()(uint64_t u64) = 0;
        virtual void operator()(double d) = 0;
        virtual void operator()(std::string_view sv) = 0;
        virtual void operator()() = 0;

        virtual bool operator==(std::nullptr_t) const = 0;
        virtual operator bool() const = 0;
    };

    template<typename F>
    class EventCbHandlerImpl : public EventCbHandler {
    public:
        template<typename Func>
        EventCbHandlerImpl(Func&& f)
            : cb(std::forward<Func>(f)) {}

        void operator()(bool b) override { invokeIf<bool>(b); }
        void operator()(int i)  override { invokeIf<int>(i); }
        void operator()(unsigned u)  override { invokeIf<unsigned>(u); }
        void operator()(int64_t i64) override { invokeIf<int64_t>(i64); }
        void operator()(uint64_t u64) override { invokeIf<uint64_t>(u64); }
        void operator()(double d)     override { invokeIf<double>(d); }
        void operator()(std::string_view sv) override { invokeIf<std::string_view>(sv); }
        void operator()() override { invokeIf<void>(); }

        bool operator==(std::nullptr_t) const override { return cb == nullptr; }
        operator bool() const override { return cb != nullptr; }

    private:
        template<typename ExpectedArg, typename... Arg>
        void invokeIf(Arg... arg) { 
            if constexpr (std::is_same_v<ExpectedArg, ArgType>) 
                cb(arg...); 
        }

        std::function<F> cb;
        using ArgType = typename FirstArgOf<F>::Type;
    };

    template <typename T>
    static constexpr bool isAllowedCbArgv() {
        return std::is_same_v<T, bool> ||
            std::is_same_v<T, int> ||
            std::is_same_v<T, unsigned> ||
            std::is_same_v<T, int64_t> ||
            std::is_same_v<T, uint64_t> ||
            std::is_same_v<T, double> ||
            std::is_same_v<T, std::string_view>;
    }

    template <typename T>
    static constexpr CbArgKind deduceFirstKind() {
        if constexpr (std::is_same_v<T, bool>)              return CbArgKind::Bool;
        else if constexpr (std::is_same_v<T, int>)          return CbArgKind::Int;
        else if constexpr (std::is_same_v<T, unsigned>)     return CbArgKind::Uint;
        else if constexpr (std::is_same_v<T, int64_t>)      return CbArgKind::Int64;
        else if constexpr (std::is_same_v<T, uint64_t>)     return CbArgKind::Uint64;
        else if constexpr (std::is_same_v<T, double>)       return CbArgKind::Double;
        else if constexpr (std::is_same_v<T, std::string_view>) return CbArgKind::String;
        else static_assert(false);
    }

    std::shared_ptr<EventCbHandler> handler;
    CbArgKind argKind_ = CbArgKind::None;
};


class StateSpace {
public:
    /// A unique identifier for a state.
    using StateDescriptor = uint64_t;

    static StateDescriptor allocDescriptor() {
        std::lock_guard<std::mutex> lock(counterMutex());

        static StateDescriptor counter{ kDeadState + 1 };

        counter = (counter == std::numeric_limits<StateDescriptor>::max())
            ? kDeadState + 1
            : counter + 1;

        return counter;
    }

    static bool isDeadState(StateSpace::StateDescriptor state) {
        return state == StateSpace::kDeadState;
    }

    static const StateDescriptor kDeadState = 0;

private:
    static std::mutex& counterMutex() {
        static std::mutex mtx;
        return mtx;
    }
};


/**
 * @brief Transition table for Thompson's construction.
 *
 * Stores transitions of the form (from, symbol) -> (to1, to2, eventCallback).
 * Thompson's construction may produce a transition with a single target
 * (to2 == kDeadState) or two targets (to2 != kDeadState).
 */
class TransitionTable {
public:
    using State = StateSpace::StateDescriptor;
    using Key = std::pair<State, EventSymbol>;
    using Value = std::tuple<State, State, EventCallback>;
    using TransitionEntry = std::pair<Key, Value>;

    /**
     * @brief Adds a state transition for the given source state and event symbol.
     *
     * Registers a transition from `from` triggered by `s`, leading to `to1`
     * or `to2`, with an optional callback `cb`. If `cb` is non-null, its
     * argument kind must match `s.expectCallbackArg()`; otherwise an
     * std::invalid_argument is thrown. An existing transition for the same
     * (`from`, `s`) pair is overwritten.
     *
     * @param from Source state of the transition.
     * @param s    Event symbol that triggers the transition.
     * @param to1  First target state.
     * @param to2  Second target state.
     * @param cb   Optional event callback; defaults to nullptr.
     *
     * @throws std::invalid_argument If `cb` is non-null and its argument kind
     *         does not match `s.expectCallbackArg()`.
     */
    void addTransition(State from, const EventSymbol& s,
                       State to1,
                       State to2,
                       EventCallback cb = nullptr) {

        if(cb && s.expectCallbackArg() != cb.argKind())
            throw std::invalid_argument(
                "callback argument mismatch for symbol '" + s.symbol() +
                "': expected " + std::string(cbArgKind2Str(s.expectCallbackArg())) +
                ", got " + std::string(cbArgKind2Str(cb.argKind())));

        transitions[{from, s}] = { to1, to2, cb };
    }

    void addTransition(State from, const EventSymbol& s, State to1,
                       EventCallback cb = nullptr) {

        addTransition(from, s, to1, StateSpace::kDeadState, cb);
    }

    bool removeTransition(State from, const EventSymbol& s) {
        return transitions.erase({ from, s }) > 0;
    }

    /**
     * @brief Looks up the transition destinations and callback for a given
     *        source state and event symbol.
     *
     * Searches for a transition registered for (`from`, `s`). If found, returns
     * the stored tuple of `(to1, to2, cb)`. If no such transition exists, returns
     * `(StateSpace::kDeadState, StateSpace::kDeadState, nullptr)`.
     *
     * @param from Source state of the transition.
     * @param s    Event symbol that triggers the transition.
     *
     * @return A tuple containing the two target states and the callback
     */
    std::tuple<State, State, EventCallback> 
    transitionDestinationOf(State from, const EventSymbol& s) const {
        auto it = transitions.find({ from, s });

        if (it == transitions.end())
            return { StateSpace::kDeadState,
                     StateSpace::kDeadState,
                     nullptr };


        return it->second;
    }

    /**
     * @brief Returns all event symbols accepted by state `s`.
     *
     * @param s Source state to query.
     * @return Set of event symbols accepted by `s`; empty if none.
     */
    std::set<EventSymbol> 
    acceptEventsOf(State s) const {
        std::set<EventSymbol> result;

        auto it = transitions.lower_bound(s);        
        while (it != transitions.end() && it->first.first == s) {
            result.insert(it->first.second);       
            ++it;
        }
        return result;                                
    }


    /// Returns all transitions whose source state is s.
    std::vector<TransitionEntry> findByFrom(State s) const {
        std::vector<TransitionEntry> result;

        auto it = transitions.lower_bound(s);
        while (it != transitions.end() && it->first.first == s) {
            result.emplace_back(it->first, it->second);
            ++it;
        }

        return result;
    }

    /// Returns all transitions whose target state (to1 or to2) is s.
    std::vector<TransitionEntry> findByTo(State s) const {
        std::vector<TransitionEntry> result;

        if (s == StateSpace::kDeadState)
            return result;

        for (const auto& [key, value] : transitions) {
            const auto& [to1, to2, cb] = value;
            if (to1 == s || to2 == s)
                result.emplace_back(key, value);
        }

        return result;
    }

    auto begin() { return transitions.begin(); }
    auto end() { return transitions.end(); }
    auto begin() const { return transitions.begin(); }
    auto end()   const { return transitions.end(); }

    auto find(const std::pair<State, EventSymbol>& k) { return transitions.find(k); }
    auto find(const std::pair<State, EventSymbol>& k) const { return transitions.find(k); }

    void erase(const std::pair<State, EventSymbol>& k) { transitions.erase(k); }

    void merge(TransitionTable& other) { transitions.merge(other.transitions); }
private:

    struct KeyLess {
        using is_transparent = void;

        bool operator()(
            const std::pair<State, EventSymbol>& a,
            const std::pair<State, EventSymbol>& b) const {
            return std::tie(a.first, a.second.symbol())
                 < std::tie(b.first, b.second.symbol());
        }

        bool operator()(const State& s,
            const std::pair<State, EventSymbol>& p) const {
            return s < p.first;
        }
        bool operator()(const std::pair<State, EventSymbol>& p,
            const State& s) const {
            return p.first < s;
        }
    };

    std::map<
        Key,
        Value,
        KeyLess
    > transitions;
};


inline std::set<StateSpace::StateDescriptor>
EpsilonClosureOf(StateSpace::StateDescriptor s,
                 const TransitionTable& t) {
    std::set<StateSpace::StateDescriptor> closure;
    std::stack<StateSpace::StateDescriptor> pending;
    pending.push(s);

    while (!pending.empty()) {
        auto current = pending.top();
        pending.pop();

        if (!closure.insert(current).second) continue;

        auto [to1, to2, _] = t.transitionDestinationOf(current, EventSymbol::Epsilon);
        if (to1 != StateSpace::kDeadState) pending.push(to1);
        if (to2 != StateSpace::kDeadState) pending.push(to2);
    }

    return closure;
}

inline std::set<StateSpace::StateDescriptor>
EpsilonClosureOf(const std::set<StateSpace::StateDescriptor>& states,
                 const TransitionTable& t) {
    std::set<StateSpace::StateDescriptor> epsClosures;

    for (auto s : states) {
        auto c = EpsilonClosureOf(s, t);
        epsClosures.insert(c.begin(), c.end());
    }

    return epsClosures;
}


/**
 * @brief A fragment of a Nondeterministic Finite Automaton (NFA) used in
 *        Thompson's construction.
 *
 * Represents an NFA fragment that can be combined via regular expression 
 * operations (union, concatenation, Kleene star). Used to build an NFA 
 * that recognizes valid event sequences for parsing JSON into a struct.
 */
class Fragment {
    friend class NFABuilder;

public:
    using State = StateSpace::StateDescriptor;

    /**
      * @brief Builds an atomic fragment for a single event symbol.
      *
      * The callback must take the same argument type as the symbol's kind,
      * or a std::invalid_argument exception is thrown.
      */
    Fragment(const EventSymbol& symbol, EventCallback cb = nullptr) {
        start = newState();
        accepting = newState();
        liveStates.insert(start);
        transitions.addTransition(start, symbol, accepting, cb);
    }

    Fragment() {
        start = newState();
        accepting = newState();
        liveStates = std::set<State>{ start };
    }

    /// Events can be invoked on this NFA fragment when parsing JSON.
    bool Null()       { step(EventSymbol::Null); return !isHalted(); }
    bool Bool(bool b) { step(EventSymbol::Bool, b); return !isHalted(); }
    bool Int(int i)   { step(EventSymbol::Int, i); return !isHalted(); }
    bool Uint(unsigned i) { step(EventSymbol::Uint, i); return !isHalted(); }
    bool Int64(int64_t i) { step(EventSymbol::Int64, i); return !isHalted(); }
    bool Uint64(uint64_t i) { step(EventSymbol::Uint64, i); return !isHalted(); }
    bool Double(double d)   { step(EventSymbol::Double, d); return !isHalted(); }
    bool String(std::string_view str) { step(EventSymbol::String, str); return !isHalted(); }
    bool Key(std::string_view str)    { step(EventSymbol{ EventSymbol::key(str) }, str); return !isHalted(); }
    bool StartObject()       { step(EventSymbol::StartObject); return !isHalted(); }
    bool EndObject(size_t n) { step(EventSymbol::EndObject, n); return !isHalted(); }
    bool StartArray()        { step(EventSymbol::StartArray); return !isHalted(); }
    bool EndArray(size_t n)  { step(EventSymbol::EndArray, n); return !isHalted(); }

    // Register callback invoked while this fragment is in the accepting state.
    void onMatch(std::function<void()> callback)  {
        onMatchCb[accepting] = callback;
    }

    /// Returns the next events that can be accepted
    std::set<EventSymbol> lookahead() const {
        std::set<EventSymbol> events;

        auto epsilonClosures = EpsilonClosureOf(liveStates, transitions);

        for (auto& eps : epsilonClosures) {
            auto accepted = transitions.acceptEventsOf(eps);

            for (auto& event : accepted) {
                if (event != EventSymbol::Epsilon)
                    events.insert(event);
            }
        }

        return events;
    }

    /// Regular expression operation: union
    Fragment operator|(Fragment& rhs) { return alternate(rhs); }

    /// Regular expression operation: concatenation
    Fragment operator+(Fragment& rhs) { return concat(rhs); }

    /// Regular expression operation: Kleene star
    Fragment star() { return KleeneStar(); }

    Fragment& operator|=(Fragment& rhs) {
        *this = (*this) | rhs;
        return *this;
    }

    Fragment& operator+=(Fragment& rhs) {
        *this = (*this) + rhs;
        return *this;
    }

    /// Returns true when a non-matching event symbol has occurred and the NFA is dead.
    bool isHalted() const { return liveStates.empty(); }

    /// Returns true when the NFA has accepted the event sequence.
    bool isAccepting() const {
        return EpsilonClosureOf(liveStates, transitions).count(accepting) > 0;
    }

    /// Returns the start state of this fragment.
    State startState() const { return start; }

    /// Returns the accepting state of this fragment.
    State acceptingState() const { return accepting; }

    /// Returns all states that belong to this fragment.
    const std::set<State>& states() const { return states_; }

    /// Returns the number of states in this fragment.
    std::size_t stateCount() const { return states_.size(); }

    void reset() { liveStates = { startState() }; }

private:
    Fragment(State start_, State accepting_)
        : start(start_),
          accepting(accepting_)
    {
        liveStates = std::set<State>{ start };
    }

    Fragment concat(Fragment& following) {
        auto selfStart = this->start;
        auto selfAccepting = this->accepting;
        auto followingStart = following.start;
        auto followingAccepting = following.accepting;

        Fragment result(selfStart, followingAccepting);
        result.merge(*this);
        result.merge(following);

        // Connect this fragment's accepting state to following's start:
        //   selfAccepting --> followingStart
        result.transitions.addTransition(
            selfAccepting,
            EventSymbol::Epsilon,
            followingStart);

        return result;
    }

    Fragment alternate(Fragment& branch) {
        auto selfStart = this->start;
        auto selfAccepting = this->accepting;
        auto branchStart = branch.start;
        auto branchAccepting = branch.accepting;

        Fragment result;
        result.merge(*this);
        result.merge(branch);

        // Branch into both fragments
        //   result.start --> selfStart
        //   result.start --> branchStart
        result.transitions.addTransition(
            result.start,
            EventSymbol::Epsilon,
            selfStart,
            branchStart);

        // Both fragments' accepting states converge to result.accepting
        //   selfAccepting   --> result.accepting
        //   branchAccepting --> result.accepting
        result.transitions.addTransition(
            selfAccepting,
            EventSymbol::Epsilon,
            result.accepting);
        result.transitions.addTransition(
            branchAccepting,
            EventSymbol::Epsilon,
            result.accepting);

        return result;
    }

    Fragment KleeneStar() {
        auto selfStart = this->start;
        auto selfAccepting = this->accepting;

        Fragment result;
        result.merge(*this);

        // Repetition loop and exit:
        //   selfAccepting --> selfStart
        //   selfAccepting --> result.accepting
        result.transitions.addTransition(
            selfAccepting,
            EventSymbol::Epsilon,
            selfStart,
            result.accepting);

        // Entry and zero-repetition exit:
        //   result.start --> selfStart
        //   result.start --> result.accepting
        result.transitions.addTransition(
            result.start,
            EventSymbol::Epsilon,
            selfStart,
            result.accepting);

        return result;
    }

    template<typename... EventArg>
    void step(const EventSymbol& symbol, EventArg... arg) {
        auto epsilonClosures = 
            EpsilonClosureOf(liveStates, transitions);

        liveStates.clear();

        for (auto e : epsilonClosures) {
            auto [s1, s2, transitionCb] = transitions.transitionDestinationOf(e, symbol);

            // invoke the event transitions callback function
            if(transitionCb) transitionCb(arg...);

            if (s1 != StateSpace::kDeadState) liveStates.insert(s1);
            if (s2 != StateSpace::kDeadState) liveStates.insert(s2);
        }

        invokeCbIfPartialFragmentMatched();
    }

    void invokeCbIfPartialFragmentMatched() {
        auto closures = EpsilonClosureOf(liveStates, 
                                         transitions);

        for (auto& state : closures) {
            const auto it = onMatchCb.find(state);

            if (it != onMatchCb.end() && it->second) {
                auto& callback = it->second;
                callback();
            }
        }
    }

    void merge(Fragment& other) {
        transitions.merge(other.transitions);
        states_.merge(other.states_);
        onMatchCb.merge(other.onMatchCb);

        other.liveStates.clear();
        other.start = StateSpace::kDeadState;
        other.accepting = StateSpace::kDeadState;
    }

    State newState() {
        auto s = StateSpace::allocDescriptor();
        states_.insert(s);

        return s;
    }


    TransitionTable transitions;
    State start;
    State accepting;
    std::set<State> liveStates;
    std::set<State> states_;
    std::map<State, std::function<void()>> onMatchCb;
};

}  // namespace detail

}  // namespace rapidjson_util 