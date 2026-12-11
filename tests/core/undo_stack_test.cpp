// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/undo_stack.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <expected>
#include <optional>
#include <vector>

namespace lilivy::core {
namespace {

// A target small enough to compare whole: a list of numbers.
using Numbers = std::vector<int>;

enum class NumberError : std::uint8_t { Negative, Empty };

// Appends a number; a negative one is rejected, before anything changes.
struct Append {
    int value;

    std::expected<void, NumberError> apply(Numbers& numbers) const {
        if (value < 0) {
            return std::unexpected(NumberError::Negative);
        }
        numbers.push_back(value);
        return {};
    }
    static void revert(Numbers& numbers) { numbers.pop_back(); }
};

// Doubles the last number, keeping the old value for revert: a record that
// carries state from apply to revert, as a document's records do.
struct DoubleLast {
    std::optional<int> previous;

    std::expected<void, NumberError> apply(Numbers& numbers) {
        if (numbers.empty()) {
            return std::unexpected(NumberError::Empty);
        }
        previous = numbers.back();
        numbers.back() *= 2;
        return {};
    }
    void revert(Numbers& numbers) const { numbers.back() = previous.value_or(0); }
};

struct Edit {
    std::optional<Append> append;
    std::optional<DoubleLast> double_last;

    std::expected<void, NumberError> apply(Numbers& numbers) {
        return append ? append->apply(numbers) : double_last->apply(numbers);
    }
    void revert(Numbers& numbers) const {
        if (append) {
            Append::revert(numbers);
        } else {
            double_last->revert(numbers);
        }
    }
};

Edit append(int value) { return Edit{.append = Append{value}, .double_last = std::nullopt}; }
Edit double_last() { return Edit{.append = std::nullopt, .double_last = DoubleLast{}}; }

using Stack = UndoStack<Edit, Numbers, NumberError>;

TEST(UndoStack, ApplyUndoRedoRoundTrips) {
    Numbers numbers;
    Stack stack;
    ASSERT_TRUE(stack.push(numbers, append(3)));
    ASSERT_TRUE(stack.push(numbers, double_last()));
    ASSERT_TRUE(stack.push(numbers, append(5)));
    const Numbers edited = numbers;
    EXPECT_EQ(edited, (Numbers{6, 5}));

    EXPECT_TRUE(stack.undo(numbers));
    EXPECT_EQ(numbers, (Numbers{6}));
    EXPECT_TRUE(stack.undo(numbers));
    EXPECT_EQ(numbers, (Numbers{3}));
    EXPECT_TRUE(stack.undo(numbers));
    EXPECT_EQ(numbers, Numbers{});
    EXPECT_FALSE(stack.can_undo());
    EXPECT_TRUE(stack.can_redo());

    for (int redone = 0; redone < 3; ++redone) {
        EXPECT_EQ(stack.redo(numbers), true);
    }
    EXPECT_EQ(numbers, edited);
    EXPECT_TRUE(stack.can_undo());
    EXPECT_FALSE(stack.can_redo());
}

TEST(UndoStack, PushClearsRedo) {
    Numbers numbers;
    Stack stack;
    ASSERT_TRUE(stack.push(numbers, append(1)));
    ASSERT_TRUE(stack.push(numbers, append(2)));
    ASSERT_TRUE(stack.undo(numbers));
    ASSERT_TRUE(stack.can_redo());

    ASSERT_TRUE(stack.push(numbers, append(7)));
    EXPECT_FALSE(stack.can_redo());
    EXPECT_EQ(stack.redo(numbers), false);
    EXPECT_EQ(numbers, (Numbers{1, 7}));
}

TEST(UndoStack, FailedApplyLeavesStackAndTargetUnchanged) {
    Numbers numbers;
    Stack stack;
    ASSERT_TRUE(stack.push(numbers, append(1)));
    ASSERT_TRUE(stack.push(numbers, append(2)));
    ASSERT_TRUE(stack.undo(numbers));

    EXPECT_EQ(stack.push(numbers, append(-4)), std::unexpected(NumberError::Negative));
    EXPECT_EQ(numbers, (Numbers{1}));
    // The redo tail survived the rejected push, and the history below it is
    // whole: one redo and two undos, no more.
    EXPECT_TRUE(stack.can_redo());
    EXPECT_EQ(stack.redo(numbers), true);
    EXPECT_EQ(numbers, (Numbers{1, 2}));
    EXPECT_TRUE(stack.undo(numbers));
    EXPECT_TRUE(stack.undo(numbers));
    EXPECT_FALSE(stack.undo(numbers));
    EXPECT_EQ(numbers, Numbers{});
}

TEST(UndoStack, UndoAndRedoOnAnEmptyStackDoNothing) {
    Numbers numbers{4};
    Stack stack;
    EXPECT_FALSE(stack.can_undo());
    EXPECT_FALSE(stack.can_redo());
    EXPECT_FALSE(stack.undo(numbers));
    EXPECT_EQ(stack.redo(numbers), false);
    EXPECT_EQ(numbers, (Numbers{4}));

    // And past either end of a history that has entries.
    ASSERT_TRUE(stack.push(numbers, append(5)));
    EXPECT_EQ(stack.redo(numbers), false);
    EXPECT_EQ(numbers, (Numbers{4, 5}));
    ASSERT_TRUE(stack.undo(numbers));
    EXPECT_FALSE(stack.undo(numbers));
    EXPECT_EQ(numbers, (Numbers{4}));
}

// A redo the target now rejects stays to be redone, and changes nothing.
TEST(UndoStack, RejectedRedoStaysRedoable) {
    Numbers numbers{1};
    Stack stack;
    ASSERT_TRUE(stack.push(numbers, double_last()));
    ASSERT_TRUE(stack.undo(numbers));
    numbers.clear();  // Behind the stack's back: the redo now has nothing to double.

    EXPECT_EQ(stack.redo(numbers), std::unexpected(NumberError::Empty));
    EXPECT_TRUE(stack.can_redo());
    EXPECT_FALSE(stack.can_undo());
    EXPECT_EQ(numbers, Numbers{});
}

TEST(UndoStack, NothingIsCleanUntilMarked) {
    Numbers numbers;
    Stack stack;
    EXPECT_FALSE(stack.is_clean());
    stack.mark_clean();
    EXPECT_TRUE(stack.is_clean());
}

// Undo and redo move away from the clean point and back to it; a push on
// top of it moves away, and an undo comes back.
TEST(UndoStack, CleanFollowsUndoRedoAndPush) {
    Numbers numbers;
    Stack stack;
    ASSERT_TRUE(stack.push(numbers, append(1)));
    ASSERT_TRUE(stack.push(numbers, append(2)));
    stack.mark_clean();
    EXPECT_TRUE(stack.is_clean());

    ASSERT_TRUE(stack.undo(numbers));
    EXPECT_FALSE(stack.is_clean());
    ASSERT_EQ(stack.redo(numbers), true);
    EXPECT_TRUE(stack.is_clean());

    ASSERT_TRUE(stack.push(numbers, append(3)));
    EXPECT_FALSE(stack.is_clean());
    ASSERT_TRUE(stack.undo(numbers));
    EXPECT_TRUE(stack.is_clean());

    // A push at the clean point forgets only redo after it: an undo of the
    // push still comes back to it.
    ASSERT_TRUE(stack.push(numbers, append(4)));
    ASSERT_TRUE(stack.undo(numbers));
    EXPECT_TRUE(stack.is_clean());
    EXPECT_EQ(numbers, (Numbers{1, 2}));
}

// A push below the clean point forgets the edits that led to it: no undo or
// redo gets back there, even at a history of the same length.
TEST(UndoStack, APushBelowTheMarkMakesCleanUnreachable) {
    Numbers numbers;
    Stack stack;
    ASSERT_TRUE(stack.push(numbers, append(1)));
    ASSERT_TRUE(stack.push(numbers, append(2)));
    stack.mark_clean();
    ASSERT_TRUE(stack.undo(numbers));

    ASSERT_TRUE(stack.push(numbers, append(7)));  // {1, 7}: as long a history, not the saved one.
    EXPECT_FALSE(stack.is_clean());
    ASSERT_TRUE(stack.undo(numbers));
    EXPECT_FALSE(stack.is_clean());
    ASSERT_TRUE(stack.undo(numbers));
    EXPECT_FALSE(stack.is_clean());
    EXPECT_FALSE(stack.can_undo());
}

// The mark is forgotten too: one left at an empty history would make the
// cleared stack, empty again, claim a state it never saved.
TEST(UndoStack, ClearForgetsHistoryAndMark) {
    Numbers numbers;
    Stack stack;
    stack.mark_clean();
    ASSERT_TRUE(stack.push(numbers, append(1)));
    ASSERT_TRUE(stack.push(numbers, append(2)));
    ASSERT_TRUE(stack.undo(numbers));

    stack.clear();
    EXPECT_FALSE(stack.can_undo());
    EXPECT_FALSE(stack.can_redo());
    EXPECT_FALSE(stack.is_clean());
    EXPECT_EQ(numbers, (Numbers{1}));  // The target is left as it is.
}

}  // namespace
}  // namespace lilivy::core
