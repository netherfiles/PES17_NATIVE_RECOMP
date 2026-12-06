#pragma once

// Reinterpretacao bit-a-bit usada pelo codigo gerado.
//
// O NDK r25.1 traz clang 14 / libc++ 14, que nao expoe std::bit_cast do C++20.
// Este cabecalho define pes17::bit_cast com a mesma semantica (constexpr,
// mesmo tamanho, tipos trivialmente copiaveis) usando __builtin_bit_cast do
// clang. Em toolchains sem o builtin, cai para std::memcpy.

#include <cstddef>
#include <cstring>
#include <type_traits>

namespace pes17 {

#if defined(__has_builtin)
#if __has_builtin(__builtin_bit_cast)
#define PES17_HAS_BUILTIN_BIT_CAST 1
#endif
#endif

template <class To, class From>
constexpr To bit_cast(const From& source) noexcept {
    static_assert(sizeof(To) == sizeof(From),
                  "pes17::bit_cast exige origem e destino do mesmo tamanho");
    static_assert(std::is_trivially_copyable<To>::value,
                  "pes17::bit_cast exige destino trivialmente copiavel");
    static_assert(std::is_trivially_copyable<From>::value,
                  "pes17::bit_cast exige origem trivialmente copiavel");
#if defined(PES17_HAS_BUILTIN_BIT_CAST)
    return __builtin_bit_cast(To, source);
#else
    To destination{};
    std::memcpy(&destination, &source, sizeof(To));
    return destination;
#endif
}

} // namespace pes17
