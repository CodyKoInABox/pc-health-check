// Result<T>: a value, or the plain-language reason it could not be obtained.
//
// Collectors and the platform layer return this instead of throwing, so an inaccessible
// data source becomes "unavailable + reason" in the report rather than an exception that
// crosses a module boundary.
#pragma once

#include <string>
#include <utility>
#include <variant>

namespace pchc {

struct Failure {
    std::wstring reason;
};

template <class T>
class Result {
public:
    // Default state: nothing was collected. Lets raw-data structs be declared up front and
    // filled in step by step; anything left untouched reads as "not collected".
    Result() : v_(std::in_place_index<1>, Failure{L"not collected"}) {}
    Result(T value) : v_(std::in_place_index<0>, std::move(value)) {}  // NOLINT: implicit by design
    Result(Failure failure) : v_(std::in_place_index<1>, std::move(failure)) {}  // NOLINT

    static Result fail(std::wstring reason) { return Result(Failure{std::move(reason)}); }

    bool ok() const noexcept { return v_.index() == 0; }
    explicit operator bool() const noexcept { return ok(); }

    // Precondition: ok(). Check first; there is no throwing accessor on purpose.
    T& value() noexcept { return *std::get_if<0>(&v_); }
    const T& value() const noexcept { return *std::get_if<0>(&v_); }
    T& operator*() noexcept { return value(); }
    const T& operator*() const noexcept { return value(); }
    T* operator->() noexcept { return &value(); }
    const T* operator->() const noexcept { return &value(); }

    // Empty when ok().
    const std::wstring& error() const noexcept {
        static const std::wstring kNone;
        const Failure* f = std::get_if<1>(&v_);
        return f ? f->reason : kNone;
    }

    // Prefixes the reason with context, e.g. "Registry HKLM\\...: Access is denied".
    Result withContext(std::wstring_view context) && {
        if (ok()) return std::move(*this);
        std::wstring r(context);
        r += L": ";
        r += error();
        return fail(std::move(r));
    }

private:
    std::variant<T, Failure> v_;
};

}  // namespace pchc
