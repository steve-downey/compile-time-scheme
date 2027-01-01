// src/smd/cl/symbol/symbol_table.hpp                              -*-C++-*-
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#ifndef SRC_SMD_CL_SYMBOL_SYMBOL_TABLE_HPP
#define SRC_SMD_CL_SYMBOL_SYMBOL_TABLE_HPP

#include <smd/cl/foundation/parse_error.hpp>
#include <smd/cl/foundation/result.hpp>
#include <smd/cl/foundation/source_pos.hpp>
#include <smd/cl/foundation/static_vector.hpp>
#include <smd/cl/symbol/symbol_id.hpp>

#include <algorithm>
#include <cassert>
#include <optional>
#include <string_view>
#include <utility>

namespace smd::cl::symbol {

/// Returns true if @p name is a standard special variable that `cl` gives
/// a meaning to without installing it: `*PRINT-BASE*`, `*PRINT-RADIX*` and
/// `*STANDARD-OUTPUT*`.
///
/// Interning either name makes its symbol special, so a program that binds
/// one binds it dynamically, as ANSI requires, and a program that never
/// names one pays nothing for it. Its global value is the machine's
/// default until the program assigns one.
[[nodiscard]] constexpr auto is_standard_special(std::string_view name)
    -> bool {
    return name == "*PRINT-BASE*" || name == "*PRINT-RADIX*" ||
           name == "*STANDARD-OUTPUT*";
}

/// The interned symbol table of decision D12.
///
/// A symbol is an entry in this table, referred to by a stable
/// @ref symbol_id, carrying a name, a value slot, a function slot, and a
/// macro slot. Identity is id comparison, not string comparison:
/// @c intern("x") twice yields equal ids, and equality of ids is what @c eq
/// means on symbols.
///
/// The table owns its name characters. Interning copies the characters into
/// the table's own pool, so a compiled program that carries this table is
/// self-contained: names are never views into the reader's datum arena or
/// any other caller storage.
///
/// An uninterned symbol (the substrate for @c gensym) is an ordinary entry
/// created by @ref make_uninterned: it carries a name for printing, but no
/// name lookup ever finds it, and interning its name yields a different
/// symbol.
///
/// Lookup by name is a binary search. The table keeps the ids of its
/// interned entries ordered by name, shorter names first and names of one
/// length in character order, so @ref find reads about log2 of the number
/// of interned names and a miss costs what a hit does. The expander and
/// the elaborator look up their fixed operator names for every top-level
/// form, most of those names are not in the program, and a search that
/// read every entry to learn that was most of what a small program cost.
///
/// The three slots are independently readable and writable, and each is
/// empty (unbound) until written. Their types are template parameters
/// because what a binding *is* belongs to later pipeline stages; the table
/// only stores them.
///
/// Capacities parameterise the table because the table is storage; they
/// never leak into @ref symbol_id or any value type (decision D14).
///
/// @tparam ValueSlot    What the value slot of a symbol holds.
/// @tparam FunctionSlot What the function slot of a symbol holds.
/// @tparam MacroSlot    What the macro slot of a symbol holds.
/// @tparam MaxSymbols   Maximum number of entries, interned or not.
/// @tparam MaxNameChars Maximum total characters across all names.
template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
class symbol_table {
  public:
    constexpr symbol_table() = default;

    /// Interns @p name: returns the id of the existing interned entry with
    /// this name if there is one, otherwise creates a fresh entry whose name
    /// is a copy of @p name in the table's own pool.
    /// @pre if @p name is not already interned, there is room for one more
    ///      entry and for @c name.size() more pooled characters
    constexpr auto intern(std::string_view name) -> symbol_id;

    /// Interns @p name without looking for it first, for a caller that
    /// already knows no interned entry has this name. It still finds the
    /// name's place in the name order, so it saves the lookup that
    /// @ref intern makes first, which is one of that function's two
    /// searches.
    /// @pre no interned entry is named @p name, and there is room for one
    ///      more entry and for @c name.size() more pooled characters
    constexpr auto intern_absent(std::string_view name) -> symbol_id;

    /// Creates a fresh uninterned entry carrying a copy of @p name.
    /// The entry is never found by @ref find or @ref intern, and repeated
    /// calls with the same name yield distinct ids.
    /// @pre there is room for one more entry and for @c name.size() more
    ///      pooled characters
    constexpr auto make_uninterned(std::string_view name) -> symbol_id;

    /// Returns the id of the interned entry named @p name, or @c nullopt if
    /// no interned entry has that name. Uninterned entries are invisible.
    [[nodiscard]] constexpr auto find(std::string_view name) const
        -> std::optional<symbol_id>;

    /// Returns the name of the entry @p id, as a view into the table's own
    /// character pool.
    /// @pre @p id names an entry of this table
    [[nodiscard]] constexpr auto name(symbol_id id) const -> std::string_view;

    /// Returns true if @p id names an interned entry, false for an
    /// uninterned one.
    /// @pre @p id names an entry of this table
    [[nodiscard]] constexpr auto is_interned(symbol_id id) const -> bool;

    /// Returns the number of entries, interned or not.
    [[nodiscard]] constexpr auto size() const -> int;

    /// Returns @p MaxSymbols, so callers can check for room before an
    /// @ref intern or @ref make_uninterned that must not overflow.
    [[nodiscard]] constexpr auto capacity() const -> int;

    /// Returns the number of pooled name characters in use.
    [[nodiscard]] constexpr auto name_chars_used() const -> int;

    /// Returns @p MaxNameChars, the pooled-character capacity.
    [[nodiscard]] constexpr auto name_chars_capacity() const -> int;

    /// Returns the value slot of @p id; empty means unbound.
    /// @pre @p id names an entry of this table
    [[nodiscard]] constexpr auto value(symbol_id id) const
        -> std::optional<ValueSlot> const &;

    /// Writes the value slot of @p id, leaving the other slots untouched.
    /// @pre @p id names an entry of this table
    constexpr auto set_value(symbol_id id, ValueSlot v) -> void;

    /// Restores unboundness without changing the other slots.
    constexpr auto clear_value(symbol_id id) -> void;
    /// Global SPECIAL proclamation, independent of value boundness.
    [[nodiscard]] constexpr auto is_special(symbol_id id) const -> bool;
    constexpr auto proclaim_special(symbol_id id) -> void;

    /// Returns the function slot of @p id; empty means unbound.
    /// @pre @p id names an entry of this table
    [[nodiscard]] constexpr auto function(symbol_id id) const
        -> std::optional<FunctionSlot> const &;

    /// Writes the function slot of @p id, leaving the other slots untouched.
    /// @pre @p id names an entry of this table
    constexpr auto set_function(symbol_id id, FunctionSlot f) -> void;

    /// Makes @p id's function slot unbound, leaving the other slots untouched.
    /// @pre @p id names an entry of this table
    constexpr auto clear_function(symbol_id id) -> void;

    /// Returns the macro slot of @p id; empty means no macro definition.
    /// @pre @p id names an entry of this table
    [[nodiscard]] constexpr auto macro(symbol_id id) const
        -> std::optional<MacroSlot> const &;

    /// Writes the macro slot of @p id, leaving the other slots untouched.
    /// @pre @p id names an entry of this table
    constexpr auto set_macro(symbol_id id, MacroSlot m) -> void;

    /// Removes @p id's macro definition, leaving the other slots untouched.
    /// @pre @p id names an entry of this table
    constexpr auto clear_macro(symbol_id id) -> void;

  private:
    // e8219367-476a-4b85-882a-87d179d1a271
    struct entry {
        int name_offset{};
        int name_length{};
        bool interned{};
        bool special = false;
        std::optional<ValueSlot> value{};
        std::optional<FunctionSlot> function{};
        std::optional<MacroSlot> macro{};
    };

    [[nodiscard]] constexpr auto name_of(entry const &e) const
        -> std::string_view;
    constexpr auto append_entry(std::string_view name, bool interned)
        -> symbol_id;
    /// Returns where @p name stands among the interned names: the position
    /// in @c by_name_ of the first entry that does not order before it,
    /// which is the entry named @p name if there is one and the place to
    /// insert it if there is not.
    [[nodiscard]] constexpr auto name_position(std::string_view name) const
        -> int;
    [[nodiscard]] constexpr auto entry_at(symbol_id id) -> entry &;
    [[nodiscard]] constexpr auto entry_at(symbol_id id) const -> entry const &;

    foundation::static_vector<entry, MaxSymbols> entries_{};
    foundation::static_vector<char, MaxNameChars> chars_{};
    /// The ids of the interned entries, ordered by name: by length, and
    /// within a length by characters. Uninterned entries are not in it,
    /// which is what makes them invisible to lookup.
    foundation::static_vector<int, MaxSymbols> by_name_{};
    // e8219367-476a-4b85-882a-87d179d1a271 end
};

// 19c820e1-8305-4f63-a239-8234a827ca29
template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::intern(std::string_view name)
    -> symbol_id {
    if (auto const existing = find(name)) {
        return *existing;
    }
    return intern_absent(name);
}
// 19c820e1-8305-4f63-a239-8234a827ca29 end

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::intern_absent(std::string_view name)
    -> symbol_id {
    return append_entry(name, true);
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto
symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
             MaxNameChars>::make_uninterned(std::string_view name)
    -> symbol_id {
    return append_entry(name, false);
}

// bc4cbac8-befd-44db-a89b-6b6be78b1714
template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::find(std::string_view name) const
    -> std::optional<symbol_id> {
    auto const at = name_position(name);
    if (at == by_name_.size() || name_of(entries_[by_name_[at]]) != name) {
        return std::nullopt;
    }
    return symbol_id{by_name_[at]};
}
// bc4cbac8-befd-44db-a89b-6b6be78b1714 end

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto
symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
             MaxNameChars>::name_position(std::string_view name) const -> int {
    // Lengths are compared first because that is one integer comparison,
    // and it settles most steps of the search without reading a character.
    auto const length = static_cast<int>(name.size());
    auto const orders_before_name = [this, name, length](int index) {
        entry const &e = entries_[index];
        return e.name_length != length ? e.name_length < length
                                       : name_of(e) < name;
    };
    auto const at = std::ranges::partition_point(by_name_, orders_before_name);
    return static_cast<int>(at - by_name_.begin());
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::name(symbol_id id) const
    -> std::string_view {
    return name_of(entry_at(id));
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::is_interned(symbol_id id) const
    -> bool {
    return entry_at(id).interned;
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::size() const -> int {
    return entries_.size();
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::capacity() const -> int {
    return MaxSymbols;
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::name_chars_used() const -> int {
    return chars_.size();
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::name_chars_capacity() const -> int {
    return MaxNameChars;
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::value(symbol_id id) const
    -> std::optional<ValueSlot> const & {
    return entry_at(id).value;
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::set_value(symbol_id id, ValueSlot v)
    -> void {
    entry_at(id).value = std::move(v);
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::clear_value(symbol_id id) -> void {
    entry_at(id).value.reset();
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::is_special(symbol_id id) const
    -> bool {
    return entry_at(id).special;
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::proclaim_special(symbol_id id)
    -> void {
    entry_at(id).special = true;
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::function(symbol_id id) const
    -> std::optional<FunctionSlot> const & {
    return entry_at(id).function;
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::set_function(symbol_id id,
                                                        FunctionSlot f)
    -> void {
    entry_at(id).function = std::move(f);
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::macro(symbol_id id) const
    -> std::optional<MacroSlot> const & {
    return entry_at(id).macro;
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::set_macro(symbol_id id, MacroSlot m)
    -> void {
    entry_at(id).macro = std::move(m);
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::clear_function(symbol_id id)
    -> void {
    entry_at(id).function.reset();
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::clear_macro(symbol_id id) -> void {
    entry_at(id).macro.reset();
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::name_of(entry const &e) const
    -> std::string_view {
    return std::string_view{chars_.begin() + e.name_offset,
                            static_cast<std::size_t>(e.name_length)};
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::append_entry(std::string_view name,
                                                        bool interned)
    -> symbol_id {
    assert(entries_.size() < entries_.capacity());
    assert(chars_.size() + static_cast<int>(name.size()) <= chars_.capacity());
    entry e{};
    e.name_offset = chars_.size();
    e.name_length = static_cast<int>(name.size());
    e.interned = interned;
    e.special = interned && is_standard_special(name);
    chars_.append_range(name);
    entries_.push_back(std::move(e));
    auto const id = entries_.size() - 1;
    if (interned) {
        auto const at = name_position(name_of(entries_[id]));
        by_name_.push_back(id);
        std::shift_right(by_name_.begin() + at, by_name_.end(), 1);
        by_name_[at] = id;
    }
    return symbol_id{id};
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::entry_at(symbol_id id) -> entry & {
    assert(id.valid() && id.index() < entries_.size());
    return entries_[id.index()];
}

template <class ValueSlot, class FunctionSlot, class MacroSlot, int MaxSymbols,
          int MaxNameChars>
constexpr auto symbol_table<ValueSlot, FunctionSlot, MacroSlot, MaxSymbols,
                            MaxNameChars>::entry_at(symbol_id id) const
    -> entry const & {
    assert(id.valid() && id.index() < entries_.size());
    return entries_[id.index()];
}

// c589354c-b5fe-4109-9eb9-31c9929ae887
/// Interns @p name in @p symbols, surfacing a full table or a full name pool
/// as a @ref foundation::parse_error at @p where rather than tripping
/// @ref symbol_table's capacity asserts. Interning a name the table already
/// holds needs no capacity and always succeeds.
///
/// Promoted here in step R5. The reader and the elaborator had each grown a
/// private copy and the evaluator wanted a third, which is the same signal
/// that promoted `foundation/` in R1. It belongs beside the table because
/// only the table knows what "full" means, and it is a free function rather
/// than a member because the checked form is a policy — diagnose, do not
/// assert — and the unchecked member is still the right call once a caller
/// has established there is room.
///
/// @tparam SymbolTable A table offering @c find, @c intern_absent and the
///                     capacity observers of @ref symbol_table.
template <class SymbolTable>
[[nodiscard]] constexpr auto intern_checked(SymbolTable &symbols,
                                            std::string_view name,
                                            foundation::source_pos where = {})
    -> foundation::result<symbol_id> {
    if (auto const existing = symbols.find(name)) {
        return *existing;
    }
    if (symbols.size() >= symbols.capacity()) {
        return foundation::parse_error{where, "symbol table full"};
    }
    if (symbols.name_chars_used() + static_cast<int>(name.size()) >
        symbols.name_chars_capacity()) {
        return foundation::parse_error{where, "symbol name storage full"};
    }
    // The search above found nothing, so the table need not search again.
    return symbols.intern_absent(name);
}
// c589354c-b5fe-4109-9eb9-31c9929ae887 end

} // namespace smd::cl::symbol

#endif
