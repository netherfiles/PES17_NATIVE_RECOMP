#pragma once

#include <cstdint>

namespace pes17::execution {

inline std::uint32_t widthMask(unsigned width) {
    return width >= 32 ? 0xffffffffu : ((1u << width) - 1u);
}

struct RotateResult {
    std::uint32_t value;
    bool carry;
    bool overflow;
};

struct DoubleShiftResult {
    std::uint32_t value;
    bool carry;
};

struct DecimalAdjustResult {
    std::uint32_t value;
    bool carry;
    bool aux;
};

inline RotateResult rotateLeft(std::uint32_t value, std::uint32_t count, unsigned width) {
    const std::uint32_t mask = widthMask(width);
    const std::uint32_t sign = 1u << (width - 1);
    const std::uint32_t amount = (count & 0x1fu) % width;
    const std::uint32_t input = value & mask;

    RotateResult result{input, false, false};
    if (amount != 0)
        result.value = ((input << amount) | (input >> (width - amount))) & mask;

    result.carry = (result.value & 1u) != 0;
    result.overflow = ((result.value & sign) != 0) != result.carry;
    return result;
}

inline RotateResult rotateRight(std::uint32_t value, std::uint32_t count, unsigned width) {
    const std::uint32_t mask = widthMask(width);
    const std::uint32_t sign = 1u << (width - 1);
    const std::uint32_t amount = (count & 0x1fu) % width;
    const std::uint32_t input = value & mask;

    RotateResult result{input, false, false};
    if (amount != 0)
        result.value = ((input >> amount) | (input << (width - amount))) & mask;

    result.carry = (result.value & sign) != 0;
    result.overflow = ((result.value & sign) != 0) !=
        ((result.value & (sign >> 1)) != 0);
    return result;
}

inline RotateResult rotateLeftThroughCarry(
    std::uint32_t value,
    std::uint32_t count,
    bool carryIn,
    unsigned width) {

    const std::uint32_t mask = widthMask(width);
    const std::uint32_t sign = 1u << (width - 1);
    const std::uint64_t wideMask = (1ull << (width + 1)) - 1ull;
    const std::uint32_t amount = (count & 0x1fu) % (width + 1);

    RotateResult result{value & mask, carryIn, false};
    if (amount == 0) return result;

    const std::uint64_t wide =
        ((static_cast<std::uint64_t>(result.value) << 1) | (carryIn ? 1ull : 0ull)) & wideMask;
    const std::uint64_t rotated =
        ((wide << amount) | (wide >> ((width + 1) - amount))) & wideMask;

    result.value = static_cast<std::uint32_t>(rotated & mask);
    result.carry = ((rotated >> width) & 1ull) != 0;
    result.overflow = ((result.value & sign) != 0) != result.carry;
    return result;
}

inline RotateResult rotateRightThroughCarry(
    std::uint32_t value,
    std::uint32_t count,
    bool carryIn,
    unsigned width) {

    const std::uint32_t mask = widthMask(width);
    const std::uint32_t sign = 1u << (width - 1);
    const std::uint64_t wideMask = (1ull << (width + 1)) - 1ull;
    const std::uint32_t amount = (count & 0x1fu) % (width + 1);

    RotateResult result{value & mask, carryIn, false};
    if (amount == 0) return result;

    const std::uint64_t wide =
        ((carryIn ? 1ull : 0ull) << width) | result.value;
    const std::uint64_t rotated =
        ((wide >> amount) | (wide << ((width + 1) - amount))) & wideMask;

    result.carry = (rotated & 1ull) != 0;
    result.value = static_cast<std::uint32_t>((rotated >> 1) & mask);
    result.overflow = ((result.value & sign) != 0) !=
        ((result.value & (sign >> 1)) != 0);
    return result;
}

inline DoubleShiftResult shiftLeftDouble(
    std::uint32_t dst,
    std::uint32_t src,
    std::uint32_t count,
    unsigned width) {

    const std::uint32_t mask = widthMask(width);
    const std::uint32_t amount = count & 0x1fu;
    dst &= mask;
    src &= mask;

    if (amount == 0) return {dst, false};
    if (amount >= width) return {src, (dst & 1u) != 0};

    const std::uint64_t combined =
        (static_cast<std::uint64_t>(dst) << width) | src;
    const std::uint32_t value = static_cast<std::uint32_t>(
        (combined >> (width - amount)) & mask);
    const bool carry = ((combined >> (2u * width - amount)) & 1ull) != 0;
    return {value, carry};
}

inline DoubleShiftResult shiftRightDouble(
    std::uint32_t dst,
    std::uint32_t src,
    std::uint32_t count,
    unsigned width) {

    const std::uint32_t mask = widthMask(width);
    const std::uint32_t amount = count & 0x1fu;
    dst &= mask;
    src &= mask;

    if (amount == 0) return {dst, false};
    if (amount >= width) return {src, ((dst >> (width - 1)) & 1u) != 0};

    const std::uint64_t combined =
        (static_cast<std::uint64_t>(src) << width) | dst;
    const std::uint32_t value = static_cast<std::uint32_t>(
        (combined >> amount) & mask);
    const bool carry = ((combined >> (amount - 1)) & 1ull) != 0;
    return {value, carry};
}

inline DecimalAdjustResult decimalAdjustAfterAddition(
    std::uint32_t value,
    bool carryIn,
    bool auxIn) {

    std::uint16_t al = static_cast<std::uint16_t>(value & 0xffu);
    bool carry = carryIn;
    bool aux = false;

    if (auxIn || (al & 0x0fu) > 9u) {
        aux = ((al & 0x0fu) + 0x06u) > 0x0fu;
        al = static_cast<std::uint16_t>(al + 0x06u);
    }
    if (carry || al > 0x9fu) {
        al = static_cast<std::uint16_t>(al + 0x60u);
        carry = true;
    }

    return {static_cast<std::uint32_t>(al & 0xffu), carry, aux};
}

inline DecimalAdjustResult decimalAdjustAfterSubtraction(
    std::uint32_t value,
    bool carryIn,
    bool auxIn) {

    std::uint16_t al = static_cast<std::uint16_t>(value & 0xffu);
    bool carry = carryIn;
    bool aux = false;

    if (auxIn || (al & 0x0fu) > 9u) {
        aux = (al & 0x0fu) < 0x06u;
        al = static_cast<std::uint16_t>(al - 0x06u);
    }
    if (carry || al > 0x9fu) {
        al = static_cast<std::uint16_t>(al - 0x60u);
        carry = true;
    }

    return {static_cast<std::uint32_t>(al & 0xffu), carry, aux};
}

} // namespace pes17::execution
