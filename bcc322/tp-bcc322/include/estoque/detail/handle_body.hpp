#ifndef GI_DETAIL_HANDLE_BODY_HPP
#define GI_DETAIL_HANDLE_BODY_HPP

#include <atomic>
#include <cstddef>
#include <utility>

namespace detail {

class ReferenceCountedBody {
protected:
    ReferenceCountedBody() = default;
    virtual ~ReferenceCountedBody() = default;

private:
    template <typename T> friend class Handle;

    void attach() noexcept {
        references_.fetch_add(1, std::memory_order_relaxed);
    }

    void detach() noexcept {
        if (references_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            delete this;
        }
    }

    std::atomic<std::size_t> references_{0};
};

template <typename T> class Handle {
public:
    template <typename... Args>
    explicit Handle(std::in_place_t, Args&&... args) : body_(new T(std::forward<Args>(args)...)) {
        body_->attach();
    }

    Handle(const Handle& other) noexcept : body_(other.body_) {
        body_->attach();
    }

    Handle& operator=(const Handle& other) noexcept {
        if (body_ != other.body_) {
            T* previous = body_;
            body_ = other.body_;
            body_->attach();
            previous->detach();
        }
        return *this;
    }

    ~Handle() {
        body_->detach();
    }

    T* operator->() noexcept {
        return body_;
    }

    const T* operator->() const noexcept {
        return body_;
    }

private:
    T* body_;
};

} // namespace detail

#endif
