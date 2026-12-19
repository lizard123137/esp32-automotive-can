#pragma once

#include <array>
#include <cstddef>
#include <iterator>

template <typename T, size_t Capacity>
class RingBuffer {
    static_assert(Capacity > 0, "Capacity must be non-zero");

public:
    void push(const T& value) {
        this->slots[this->tail] = value;
        this->tail = (this->tail + 1) % Capacity;
        if (this->count < Capacity) {
            ++this->count;
        } else {
            this->head = (this->head + 1) % Capacity;
        }
    }

    size_t size() const { return this->count; }
    bool full() const { return this->count == Capacity; }

    class const_iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = T;
        using difference_type = std::ptrdiff_t;
        using pointer = const T*;
        using reference = const T&;

        reference operator*() const { return this->ring->slots[(this->ring->head + this->index) % Capacity]; }
        pointer operator->() const { return &**this; }
        const_iterator& operator++() {
            ++this->index;
            return *this;
        }
        const_iterator operator++(int) {
            const_iterator tmp = *this;
            ++this->index;
            return tmp;
        }
        bool operator==(const const_iterator& other) const { return this->index == other.index; }
        bool operator!=(const const_iterator& other) const { return this->index != other.index; }

    private:
        friend class RingBuffer;
        const_iterator(const RingBuffer* ring, size_t index) : ring(ring), index(index) {}

        const RingBuffer* ring;
        size_t index;
    };

    const_iterator begin() const { return const_iterator(this, 0); }
    const_iterator end() const { return const_iterator(this, this->count); }

private:
    std::array<T, Capacity> slots{};
    size_t head = 0;
    size_t tail = 0;
    size_t count = 0;
};
