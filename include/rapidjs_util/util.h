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

#include <rapidjson/writer.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/document.h>
#include <rapidjson/cursorstreamwrapper.h>
#include <stdexcept>
#include <string_view>

#include "rapidjs_util/value.h"
#include "rapidjs_util/nfa.h"

namespace rapidjson_util {

/**
 * @brief Serialize a C++ struct to JSON string
 *
 * @param s The struct instance to serialize, whose members are  
 *          described by the RAPIDJSON_UTIL_DESCRIBE_MEMBERS macro
 * 
 * @return JSON string representation of the struct
 *
 * 
 * @code
 * struct Person {
 *     std::string name;
 *     int age;
 * };
 *
 * RAPIDJSON_UTIL_DESCRIBE_MEMBERS(Person, (name, age))
 *
 * Person p{"John", 30};
 * std::string json = marshal(p);  // {"name":"John","age":30}
 * @endcode
 */
template<typename Struct> 
std::string marshal(const Struct& s) {
    return detail::marshalImpl(s);
}


/**
 * @brief Deserialize a JSON string to populate a C++ struct
 *
 * @param json JSON string to parse and deserialize
 * @param s The struct instance to populate with deserialized data, whose 
 *          members are described by the RAPIDJSON_UTIL_DESCRIBE_MEMBERS macro
 *
 *
 * @code
 * struct Person {
 *     std::string name;
 *     int age;
 * };
 * RAPIDJSON_UTIL_DESCRIBE_MEMBERS(Person, (name, age))
 *
 * Person p;
 * unmarshal(R"({"name":"Alice","age":25})", p);
 * // p.name == "Alice", p.age == 25
 * @endcode
 */
template<typename Struct>
void unmarshal(std::string_view json, Struct& s) {
    return detail::unmarshalImpl(json, s);
}


/**
 * @brief Exception thrown when a JSON object member fails to deserialize
 */
class SerializationError : public std::runtime_error {
public:
    SerializationError(std::string_view what) 
        : runtime_error(std::string(what)) { }
};


/**
 * @brief Exception thrown when required JSON member is missing
 */
class MemberNotFoundError : public SerializationError {
public:
    MemberNotFoundError(std::string_view member, std::string_view context)
        : SerializationError(
            std::string("JSON doesn't match the struct, required field \"")
            .append(member)
            .append("\" not found")
            .append(context)) { }
};


/**
 * @brief Exception thrown when JSON value type doesn't match the expected type of structs
 */
class TypeMismatchError : public SerializationError {
public:
    TypeMismatchError(std::string_view what, std::string_view context)
        : SerializationError(std::string(what).append(context)) { }
};


/**
 * @brief Exception thrown when the JSON input has invalid syntax
 */
class InvalidJsonError : public SerializationError {
public:
    InvalidJsonError(std::string_view what, std::string_view context)
        : SerializationError(std::string(what).append(context)) { }
};


/**
 * @brief Exception thrown when attempting to parse an empty JSON string
 */
class EmptyJsonStringError : public SerializationError {
public:
    EmptyJsonStringError() 
        : SerializationError("The JSON string to be parsed is empty") { }
};


/**
 * @brief Exception thrown when deserialization fails due to out-of-memory.
 */
class DeserializationError : public std::runtime_error {
public:
    DeserializationError()
        : std::runtime_error("Deserialize struct to JSON string failed") {}
};


namespace detail {

struct ErrDiagnostic {
    std::set<EventSymbol> expect;
    EventSymbol actual;
    std::string currentKey;
};

class ErrorThrower {
public:
    ErrorThrower(std::string_view json, size_t _column, size_t _line, size_t _offset):
        col(_column), line(_line), offset(_offset)
    {
        size_t lineEnd = json.find('\n', offset);   
        if (lineEnd == std::string_view::npos)
            lineEnd = json.size();

        size_t start = (col > contextRadius)
            ? offset - contextRadius
            : offset - col;
        size_t end = std::min(offset + contextRadius, lineEnd);

        context = json.substr(start, end - start);
        // Strip tabs from the context 
        for (char& c : context) if (c == '\t') c = ' ';
    }

    void throwOnError(rapidjson::ParseErrorCode err, const ErrDiagnostic& diagnostic) {
        using namespace rapidjson;
        if (err == kParseErrorTermination)
            doThrowOnTermination(diagnostic);

        if (err == kParseErrorDocumentEmpty)
            throw EmptyJsonStringError{};

        throw InvalidJsonError("The provided JSON text has invalid syntax", fmtContextErrMsg());
    }

private:
    void doThrowOnTermination(const ErrDiagnostic& diagnostic) {
        auto expect = diagnostic.expect;
        auto actual = diagnostic.actual;
        auto currentKey = diagnostic.currentKey;

        if (expect.empty())
            throw SerializationError("Serialize JSON string to struct failed: Terminate " + fmtContextErrMsg());

        if (expect.size() == 1 && expect.begin()->isKeySymbol()) {
            auto key = *expect.begin();
            throw MemberNotFoundError(key.getKeyName(), fmtContextErrMsg());
        }

        std::string errMsg;
        errMsg += "Deserialization of member \"" + currentKey + "\" failed: ";
        errMsg += "Expected " + expectTypes(expect) + ", ";
        errMsg += "got " + getEventText(actual) + ",";

        throw TypeMismatchError(errMsg, fmtContextErrMsg());
    }

    std::string expectTypes(const std::set<EventSymbol>& expect) {
        assert(!expect.empty());

        // Single expected type: no separator or "or" needed
        if (expect.size() == 1)
            return getEventText(*expect.begin());

        std::string result;
        auto it = expect.begin();
        auto last = std::prev(expect.end());   // points to the last element

        // First element
        result += getEventText(*it);
        ++it;

        // Middle elements: comma-separated
        for (; it != last; ++it) {
            result += ", " + getEventText(*it);
        }

        // Last element: joined with " or " instead of a comma
        result += " or " + getEventText(*it);
        return result;
    }

    std::string getEventText(EventSymbol s) {
        if (s.isKeySymbol())
            return "a member name \"" + s.getKeyName() + "\"";

        if (s == EventSymbol::StartObject) return "Object";
        if (s == EventSymbol::EndObject)   return "'}' (End Of Object)";
        if (s == EventSymbol::StartArray)  return "Array";
        if (s == EventSymbol::EndArray)    return "']' (End of Array)";
        if (s == EventSymbol::Null)        return "Null";
        if (s == EventSymbol::Bool)        return "Bool";
        if (s == EventSymbol::Int)         return "Int";
        if (s == EventSymbol::Uint)        return "Uint";
        if (s == EventSymbol::Int64)       return "Int64";
        if (s == EventSymbol::Uint64)      return "Uint64";
        if (s == EventSymbol::Double)      return "Double";
        if (s == EventSymbol::String)      return "String";

        assert(false); return "";
    }

    std::string fmtContextErrMsg() {
        std::string contextErrMsg = " at line " + std::to_string(line)
            + ", column " + std::to_string(col) + " near \n" + context;

        return contextErrMsg;
    }

    size_t contextRadius = 20;
    size_t col;
    size_t line;
    size_t offset;
    std::string context;
};

/**
 * @brief Builds a Nondeterministic Finite Automaton (NFA) from the structure of
 *        an object, so that the automaton can recognize valid JSON inputs
 *        conforming to that structure.
 *
 * Note: JSON itself is a context-free language and cannot, in general, be
 * recognized by an NFA. However, for a *predefined* schema, the matching
 * JSON documents form a regular language: the schema fixes a finite
 * sequence of keys, nested objects, and arrays with a fixed shape or a
 * repeated element pattern. Consequently, an NFA can be constructed
 * specifically for that schema and used to recognize matching inputs during
 * parsing.
 */
class NFABuilder {
public:
    NFABuilder(Value _root) : root(std::move(_root)) {
        assert(root.isObject());
    }

    /**
      * @brief Builds and returns the NFA that recognizes the event sequence
      *        corresponding to the root Value.
      *
      * As events are matched by the automaton, the callbacks attached to the
      * transitions are invoked, writing the parsed JSON values into the root
      * Value object. The root Value object then propagate the values into the
      * target struct through their member pointers.
      *
      * @return A reference to the constructed NFA
      */
    Fragment& buildNFA() {
        nfa = buildNFAFragment(root);
        return nfa;
    }

private:
    Fragment buildNFAFragment(Value& v) {

        if (v.isPrimitive()) {
            auto p = v.asPrimitive();
            return buildNFAFragment(p);
        }
        else if (v.isObject()) {
            auto o = v.asObject();
            return buildNFAFragment(o);
        }
        else if (v.isArray()) {
            auto a = v.asArray();
            return buildNFAFragment(a);
        }
        else
            assert(false); return Fragment{};
    }

    Fragment buildNFAFragment(Value::PrimitiveType p) {
        Fragment result;

        buildPrimitiveFragment(p, result);

        if (p.canBeNone())
            result |= mkFrag(EventSymbol::Null,
                [p]() mutable
                { p.setNone(); });

        return result;
    }

    Fragment buildNFAFragment(Value::ObjectType object) {
        Fragment result = mkFrag(EventSymbol::StartObject);

        buildObjectBodyFragment(object, result);

        result += mkFrag(EventSymbol::EndObject);

        if (object.canBeNone())
            result |= mkFrag(EventSymbol::Null, [object]() mutable {object.setNone(); });

        return result;
    }

    Fragment buildNFAFragment(Value::ArrayType array) {
        Fragment result = mkFrag(EventSymbol::StartArray);

        buildArrayBodyFragment(array, result);

        result += mkFrag(EventSymbol::EndArray);

        if (array.canBeNone())
            result |= mkFrag(EventSymbol::Null, [array]() mutable {array.setNone(); });

        return result;
    }

private:
    void buildPrimitiveFragment(Value::PrimitiveType p, Fragment& result) {
        if (p.isBool())
            result = mkFrag(EventSymbol::Bool,
                [p](bool b) mutable
                { p.setBool(b); });

        else if (p.isInt())
            result = mkFrag(EventSymbol::Int,
                [p](int v) mutable
                { p.setInt(v); })
            | mkFrag(EventSymbol::Uint,
                [p](unsigned v) mutable
                { p.setInt(static_cast<int>(v)); });

        else if (p.isUint())
            result = mkFrag(EventSymbol::Uint,
                [p](unsigned v) mutable
                { p.setUint(v); });

        else if (p.isInt64())
            result = mkFrag(EventSymbol::Int64,
                [p](int64_t v) mutable
                { p.setInt64(v); })
            | mkFrag(EventSymbol::Uint64,
                [p](uint64_t v) mutable
                { p.setInt64(static_cast<int64_t>(v)); });

        else if (p.isUint64())
            result = mkFrag(EventSymbol::Uint64,
                [p](uint64_t v) mutable
                { p.setUint64(v); })
            | mkFrag(EventSymbol::Uint,
                [p](unsigned v) mutable
                { p.setUint64(static_cast<uint64_t>(v)); });

        else if (p.isFloat())
            result = mkFrag(EventSymbol::Double,
                [p](double v) mutable
                { p.setFloat(static_cast<float>(v)); });

        else if (p.isDouble())
            result = mkFrag(EventSymbol::Double,
                [p](double v) mutable
                { p.setDouble(v); });

        else if (p.isString())
            result = mkFrag(EventSymbol::String,
                [p](std::string_view v) mutable
                { p.setString(v); });

        else
            assert(false);
    }

    void buildObjectBodyFragment(Value::ObjectType object, Fragment& result) {
        if (object.isNone())
            object.reinit();

        for (auto& member : object) {
            auto& name = member.name();
            auto& value = member.value();

            result += mkFrag(EventSymbol::key(name));
            result += buildNFAFragment(value);
        }
    }

    void buildArrayBodyFragment(Value::ArrayType array, Fragment& result) {
        if (array.isNone())
            array.reinit();

        if (!array.isResizable()) {
            for (auto& item : array)
                result += buildNFAFragment(item);

            return;
        }

        // Clear the underlying array.
        array.resize(0);

        // The reference to the pending item holder of the underlying array
        Value& pendingItemHolder = array.pendingItem();

        // Build an NFA fragment that uses the regex Kleene star operation
        // to match a variable-length array
        auto repeat = buildNFAFragment(pendingItemHolder);
        repeat = repeat.star();
        repeat.onMatch(makeAppendOnMatch(array, repeat));

        result += repeat;
    }

    template<typename Callback = std::nullptr_t>
    Fragment mkFrag(EventSymbol symbol, Callback cb = nullptr) {
        return Fragment(symbol, EventCallback{ cb });
    }

    /**
     * A variable-length array is matched with `*`. After each element is parsed,
     * the callback appends the pending item into the underlying array. If the 
     * pending item has become `none`, its backing object memory was released and member 
     * pointers are dangling; the callback reinits it and rewires it into the NFA.
     */
    std::function<void()> makeAppendOnMatch(Value::ArrayType array, Fragment& repeat) {
        // Star (`*`) may match zero occurrences; skip the first zero-length match.
        bool  firstTime = true;
        return[this, array, repeat, firstTime]() mutable {
            if (firstTime) {
                firstTime = false;
                return;
            }

            // Appends the current pending item to the underlying array.
            array.appendPendingItem();

            // If the current pending item is none, its backing object has been released
            // and its member pointers are dangling. Reinit it, rebuild the corresponding 
            // fragment, and replace the old fragment in the NFA accordingly.
            auto &pendingPlaceHolder = array.pendingItem();
            if (pendingPlaceHolder.isNone()) {
                pendingPlaceHolder.reinit();

                Fragment oldRepeat = repeat;
                Fragment newRepeat = buildNFAFragment(pendingPlaceHolder).star();

                replaceFragment(nfa, oldRepeat, newRepeat);

                repeat = newRepeat;
            }

        };
    }

    void replaceFragment(Fragment& target, const Fragment& _old, Fragment& _new) {
        rewireFragmentEntryExit(_old, _new);
        unpatch(target, _old);
        patch(target, _new);
        target.liveStates = { _new.start };
    }

    void rewireFragmentEntryExit(const Fragment& _old, Fragment& _new) {
        rewireEntry(_old, _new);
        rewireExit(_old, _new);
    }

    void rewireEntry(const Fragment& _old, Fragment& _new) {
        using TranEntry = TransitionTable::TransitionEntry;
        auto trans = _new.transitions.findByFrom(_new.start);

        // Remove old transitions whose source is _new.start.
        for (const auto& [k, v] : trans) {
            _new.transitions.removeTransition(k.first, k.second);
        }

        // Reinsert them with _old.start as the new source.
        for (auto& [k,v] : trans) {
            auto [from, sym] = k;
            auto [s1, s2, cb] = v;
            _new.transitions.addTransition(_old.start, sym, s1, s2, cb);
        }

        _new.states_.erase(_new.start);
        _new.states_.insert(_old.start);
        _new.start = _old.start;
    }

    void rewireExit(const Fragment& _old, Fragment& _new) {
        using TranEntry = TransitionTable::TransitionEntry;
        auto trans = _new.transitions.findByTo(_new.accepting);

        // Remove old transitions whose destination is _new.accepting.
        for (const auto& [k, v] : trans) {
            _new.transitions.removeTransition(k.first, k.second);
        }

        // Reinsert them with _old.accepting as the new destination.
        for (auto& [k, v] : trans) {
            auto [from, sym] = k;
            auto [s1, s2, cb] = v;

            if (s1 == _new.accepting) s1 = _old.accepting;
            if (s2 == _new.accepting) s2 = _old.accepting;

            _new.transitions.addTransition(from, sym, s1, s2, cb);
        }

        _new.states_.erase(_new.accepting);
        _new.states_.insert(_old.accepting);
        _new.accepting = _old.accepting;
    }

    void unpatch(Fragment& target, const Fragment& old) {
        transDifference(target.transitions, old.transitions);
        stateDifference(target.states_, old.states_);
    }

    void patch(Fragment& target, const Fragment& _new) {
        transMerge(target.transitions, _new.transitions);
        stateMerge(target.states_, _new.states_);
    }

    void transDifference(TransitionTable& target, 
                   const TransitionTable& toRemove) {
        for (auto&& [key, value] : toRemove) {
            auto it = target.find(key);
            if (it != target.end())
                target.erase(key);
        }
    }

    void stateDifference(std::set<StateSpace::StateDescriptor>& target, 
                   const std::set<StateSpace::StateDescriptor>& toRemove) {
        for (auto&& item : toRemove) 
            target.erase(item);
        
    }

    void transMerge(TransitionTable& target,
              const TransitionTable& toRemove) {
        for (auto&& [key, value] : toRemove) {
            auto [from, sym] = key;
            auto [s1, s2, cb] = value;

            target.addTransition(from, sym, s1, s2, cb);
        }
    }

    void stateMerge(std::set<StateSpace::StateDescriptor>& target,
              const std::set<StateSpace::StateDescriptor>& toRemove) {
        for (auto&& item : toRemove)
            target.insert(item);
    }

    Value root;
    Fragment nfa;
};

using SizeType = unsigned;

class JsonReader {
public:

    JsonReader(Value root) : 
        builder(std::move(root)), 
        nfa(builder.buildNFA()) {
    }

    bool Null() {
        expect = lookahead();
        actual = EventSymbol::Null;

        return nfa.Null();
    }
    bool Bool(bool b) {
        expect = lookahead();
        actual = EventSymbol::Bool;

        return nfa.Bool(b);
    }
    bool Int(int i) {
        expect = lookahead();
        actual = EventSymbol::Int;

        return nfa.Int(i);
    }
    bool Uint(unsigned i) {
        expect = lookahead();
        actual = EventSymbol::Uint;

        return nfa.Uint(i);
    }
    bool Int64(int64_t i) {
        expect = lookahead();
        actual = EventSymbol::Int64;

        return nfa.Int64(i);
    }
    bool Uint64(uint64_t i) {
        expect = lookahead();
        actual = EventSymbol::Uint64;

        return nfa.Uint64(i);
    }
    bool Double(double d) {
        expect = lookahead();
        actual = EventSymbol::Double;

        return nfa.Double(d);
    }
    bool RawNumber(const char*, SizeType, bool) {
        return true;
    }
    bool String(const char* s, SizeType n, bool) {
        expect = lookahead();
        actual = EventSymbol::String;

        return nfa.String(std::string_view(s, n));
    }
    bool Key(const char* s, SizeType n, bool) {
        expect = lookahead();
        actual = EventSymbol::key(std::string_view(s, n));
        if(!isInArray)
            currentKey = std::string(s, n);

        return nfa.Key(std::string_view(s, n));
    }
    bool StartObject() {
        expect = lookahead();
        actual = EventSymbol::StartObject;

        return nfa.StartObject();
    }
    bool EndObject(SizeType n) {
        expect = lookahead();
        actual = EventSymbol::EndObject;

        return nfa.EndObject(n);
    }
    bool StartArray() {
        expect = lookahead();
        actual = EventSymbol::StartArray;
        isInArray = true;

        return nfa.StartArray();
    }
    bool EndArray(SizeType n) {
        expect = lookahead();
        actual = EventSymbol::EndArray;
        isInArray = false;

        return nfa.EndArray(n);
    }

    ErrDiagnostic getDiagnostic() const {
        return { expect, actual, currentKey };
    }

private:
    std::set<EventSymbol>
    lookahead() {
        auto expect = nfa.lookahead();

        // If Null is present, it is always paired with one other event
        expect.erase(EventSymbol::Null);

        // When only two candidates remain, drop the redundant unsigned variant.
        auto onlyThese = [&expect](EventSymbol a, EventSymbol b) {
            return expect.size() == 2 && expect.count(a) && expect.count(b);
        };

        if (onlyThese(EventSymbol::Int, EventSymbol::Uint))
            expect.erase(EventSymbol::Uint);

        if (onlyThese(EventSymbol::Int64, EventSymbol::Uint64))
            expect.erase(EventSymbol::Uint64);

        return expect;
    }


    NFABuilder builder;
    Fragment& nfa;
    std::set<EventSymbol> expect;
    EventSymbol actual = EventSymbol::Epsilon;
    std::string currentKey;
    bool isInArray = false;
};


template<typename Handler>
class JsonWriter : private Handler {
public:
    using Handler::Handler;

    void writeToJson(const Value& root) {
        assert(root.isObject());

        auto obj = root.asConstObject();

        bool ok = write(obj);
        if (!ok)
            throw DeserializationError();
    }

private:
    bool write(const Value& v) {
        if (v.isNone()) {
            return Null();
        }
        else if (v.isPrimitive()) {
            auto p = v.asConstPrimitive();
            return write(p);
        }
        else if (v.isObject()) {
            auto o = v.asConstObject();
            return write(o);
        }
        else if (v.isArray()) {
            auto a = v.asConstArray();
            return write(a);
        }
        else {
            assert(false);
            return false;
        }
    }

    bool write(Value::ConstPrimitiveType p) {
        if (p.isBool())        return Bool(p.getBool());
        else if (p.isInt())    return Int(p.getInt());
        else if (p.isUint())   return Uint(p.getUint());
        else if (p.isInt64())  return Int64(p.getInt64());
        else if (p.isUint64()) return Uint64(p.getUint64());
        else if (p.isFloat())  return Float(p.getFloat());
        else if (p.isDouble()) return Double(p.getDouble());
        else if (p.isString()) return String(p.getString());
        else { assert(false);  return false; }
    }

    bool write(Value::ConstObjectType object) {
        if(UNLIKELY(!StartObject()))
            return false;


        for (auto& member : object) {
            auto& name = member.name();
            auto& value = member.value();

            if (UNLIKELY(!Key(name)))
                return false;


            if (UNLIKELY(!write(value)))
                return false;
        }

        return EndObject();
    }

    bool write(Value::ConstArrayType array) {
        if (UNLIKELY(!StartArray()))
            return false;
      

        for (auto& elem : array) {
            if (UNLIKELY(!write(elem)))
                return false;
        }
            
        return EndArray();
    }

    bool Float(float f) {
        return Double(static_cast<double>(f));
    }

    bool String(std::string_view str) {
        auto size = static_cast<SizeType>(str.size());

        return Handler::String(str.data(), size);
    }

    bool Key(std::string_view name) {
        return Handler::Key(name.data(), 
            static_cast<SizeType>(name.size()));
    }

    bool UNLIKELY(bool x) {
        return x;
    }
};


template<typename Struct>
std::string marshalImpl(const Struct& s) {
    static_assert(is_jsonable_struct_v<Struct>,
        "Use the RAPIDJSON_UTIL_DESCRIBE_MEMBERS macro to declare serializable struct members");

    using namespace rapidjson;

    Value root(&s);
    StringBuffer buffer;
    JsonWriter<Writer<StringBuffer>> writer(buffer);

    writer.writeToJson(root);

    return buffer.GetString();
}

template<typename Struct>
void unmarshalImpl(std::string_view json, Struct& s)  {
    static_assert(is_jsonable_struct_v<Struct>,
        "Use the RAPIDJSON_UTIL_DESCRIBE_MEMBERS macro to declare serializable struct members");

    using namespace rapidjson;

    StringStream ss{ json.data() };
    CursorStreamWrapper<StringStream> stream(ss);

    JsonReader handler{ Value{&s} };
    Reader parser;

    ParseResult ok = parser.Parse(stream, handler);
    if (!ok) {
        auto c = stream.GetColumn();
        auto r = stream.GetLine();
        auto offset = ok.Offset();
        ErrorThrower e(json, c, r, offset);

        e.throwOnError(ok.Code(), handler.getDiagnostic());
    }
}


}  // namespace detail

}  // namespace rapidjson_util 