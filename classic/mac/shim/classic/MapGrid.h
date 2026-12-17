// MapGrid: one of MapController's 250 x 250 tile layers (client/game/Mapprotection.h), with storage for the loaded
// map's own size. classic/patches/client-game-Mapprotection.h.patch puts it in place of the fixed arrays; the patch
// and the reason are in classic/docs/DEVIATIONS.md ("MapController sized to the map").
//
// The game indexes a layer as before, grid[x][y], and sees the same values it would see in the array:
//
// - Cells inside the map (x <= width, y <= height, MapController's own fields) are stored as an array of the map's
//   size.
// - Cells outside the map hold what the game last wrote there, kept compactly: one value most of them share (0
//   after the game's clearing; the map's fill tile in the ground layer, which the game fills everywhere), a bit
//   each for the cells that hold a second value (a sweep of the whole layer on its way), and the few others one by
//   one. A write there is caught (it lands in a one-cell sink, checked at the layer's next access).
// - An index that runs past the end of a row (y = -1 or 250) reaches the next row's cell, as in the array; one that
//   runs off the array altogether (which in the array read a neighbouring field) reads 0.
// - A change of the map's size re-fits the storage: cells that come inside take their value from outside, and
//   cells that go outside keep theirs there.
#pragma once

#include <cstddef>
#include <cstring>
#include <map>
#include <vector>

namespace classic {

template <typename T, int N = 250>
class MapGrid {
public:
    // The map's largest x and y, as MapController keeps them (its `width` and `height`).
    MapGrid(const int* width, const int* height) : width_(width), height_(height) {}
    ~MapGrid() { delete[] cells_; }
    MapGrid(const MapGrid&) = delete;
    MapGrid& operator=(const MapGrid&) = delete;

    class Row {
    public:
        Row(MapGrid* grid, int x) : grid_(grid), x_(x) {}
        T& operator[](int y) const { return grid_->At(x_, y); }

    private:
        MapGrid* grid_;
        int x_;
    };

    Row operator[](int x) { return Row(this, x); }
    Row operator[](int x) const { return Row(const_cast<MapGrid*>(this), x); }

    void Clear()
    {
        delete[] cells_;
        cells_ = nullptr;
        rows_ = cols_ = 0;
        pending_ = -1;
        common_ = T();
        marked_ = 0;
        std::vector<unsigned char>().swap(marks_);
        others_.clear();
    }

    // The bytes the layer holds now (the status line's memory figure).
    long StoredBytes() const
    {
        return static_cast<long>(rows_) * cols_ * static_cast<long>(sizeof(T)) + static_cast<long>(marks_.size()) +
               static_cast<long>(others_.size()) * static_cast<long>(sizeof(int) + sizeof(T) + 16);
    }

private:
    T& At(int x, int y)
    {
        if (pending_ < 0 && static_cast<unsigned>(x) < static_cast<unsigned>(rows_) &&
            static_cast<unsigned>(y) < static_cast<unsigned>(cols_) && rows_ == *width_ + 1 && cols_ == *height_ + 1)
            return cells_[Times(x, cols_) + y];
        Settle();
        // An index past a row's end reaches the next row, as in the array: the 68000 divides only then.
        if (y < 0 || y >= N) {
            const int index = x * N + y;
            if (index < 0 || index >= N * N) {
                sink_ = T();
                return sink_;
            }
            x = index / N;
            y = index % N;
        } else if (x < 0 || x >= N) {
            sink_ = T();
            return sink_;
        }
        Fit();
        if (x < rows_ && y < cols_)
            return cells_[Times(x, cols_) + y];
        pending_ = Times(x, N) + y;
        sink_ = Outside(pending_);
        return sink_;
    }

    // A value written outside the map since the last access: keep it.
    void Settle()
    {
        if (pending_ < 0)
            return;
        const int index = pending_;
        pending_ = -1;
        SetOutside(index, sink_);
    }

    // An outside cell's value: one of the few kept one by one, the second value where its bit is set, else the
    // value most outside cells share.
    T Outside(int index) const
    {
        if (!others_.empty()) {
            const auto found = others_.find(index);
            if (found != others_.end())
                return found->second;
        }
        return Marked(index) ? second_ : common_;
    }

    bool Marked(int index) const
    {
        return marked_ != 0 && (marks_[static_cast<unsigned>(index) >> 3] & (0x80U >> (index & 7))) != 0;
    }

    void Mark(int index, bool on)
    {
        if (marks_.empty())
            marks_.assign(N * N / 8 + 1, 0);
        unsigned char& byte = marks_[static_cast<unsigned>(index) >> 3];
        const auto bit = static_cast<unsigned char>(0x80U >> (index & 7));
        if (on) {
            byte = static_cast<unsigned char>(byte | bit);
            ++marked_;
        } else {
            byte = static_cast<unsigned char>(byte & ~bit);
            --marked_;
        }
    }

    // Writes an outside cell (one whose bit is clear and that isn't kept one by one, or one that is).
    void SetOutside(int index, T value)
    {
        if (!others_.empty()) {
            const auto found = others_.find(index);
            if (found != others_.end()) {
                if (found->second == value)
                    return;
                others_.erase(found); // the cell holds `common_` again (its bit is clear), then takes the write
            }
        }
        const bool marked = Marked(index);
        if (value == (marked ? second_ : common_))
            return;
        // A third value, while few cells hold the second: those few are kept one by one instead, and the new value
        // takes the bits (a sweep of the layer starting while a handful of other cells stand out).
        if (!marked && marked_ > 0 && marked_ <= kFewMarked && !(value == second_) && !(value == common_))
            Demote();
        if (marked && value == common_) {
            Mark(index, false);
        } else if (!marked && (marked_ == 0 || value == second_)) {
            second_ = value;
            Mark(index, true);
        } else {
            if (marked)
                Mark(index, false);
            others_[index] = value;
        }
        // Every outside cell holds the second value: it becomes the common one.
        if (others_.empty() && marked_ == OutsideCount() && marked_ > 0) {
            common_ = second_;
            marked_ = 0;
        }
        if (marked_ == 0 && !marks_.empty())
            std::vector<unsigned char>().swap(marks_); // no bit set: the bits' memory goes back
    }

    // The cells holding the second value, kept one by one instead; no bit is left set.
    void Demote()
    {
        for (std::size_t byte = 0; byte < marks_.size() && marked_ > 0; ++byte) {
            if (marks_[byte] == 0)
                continue;
            for (int bit = 0; bit < 8; ++bit)
                if (marks_[byte] & (0x80U >> bit)) {
                    others_[static_cast<int>(byte * 8) + bit] = second_;
                    --marked_;
                }
            marks_[byte] = 0;
        }
        std::vector<unsigned char>().swap(marks_);
    }

    // Takes a cell out of the outside store (it is coming inside); returns its value.
    T TakeOutside(int index)
    {
        const T value = Outside(index);
        others_.erase(index);
        if (Marked(index))
            Mark(index, false);
        return value;
    }

    long OutsideCount() const { return static_cast<long>(N) * N - static_cast<long>(rows_) * cols_; }

    void Fit()
    {
        if (cells_ && *width_ + 1 == rows_ && *height_ + 1 == cols_)
            return; // the common case, before the clamping
        const int rows = Clamp(*width_ + 1);
        const int cols = Clamp(*height_ + 1);
        if (rows == rows_ && cols == cols_ && cells_)
            return;
        T* cells = new T[static_cast<unsigned long>(rows) * cols]();
        // Cells inside both keep their value; cells coming inside take theirs from outside.
        for (int x = 0; x < rows; ++x)
            for (int y = 0; y < cols; ++y)
                cells[x * cols + y] = x < rows_ && y < cols_ ? cells_[x * cols_ + y] : TakeOutside(x * N + y);
        T* old = cells_;
        const int old_rows = rows_;
        const int old_cols = cols_;
        cells_ = cells;
        rows_ = rows;
        cols_ = cols;
        // Cells going outside keep their value there.
        for (int x = 0; x < old_rows; ++x)
            for (int y = 0; y < old_cols; ++y)
                if (x >= rows || y >= cols)
                    SetOutside(x * N + y, old[x * old_cols + y]);
        delete[] old;
    }

    static int Clamp(int size) { return size < 1 ? 1 : size > N ? N : size; }
    // a * b for 0 <= a, b <= N (the product fits 16 bits): one MULU.W on the 68000, not the library's 32-bit
    // multiply, which the profile showed in every cell access of a busy map's draw.
    static int Times(int a, int b)
    {
        return static_cast<int>(static_cast<unsigned>(static_cast<unsigned short>(a)) * static_cast<unsigned short>(b));
    }

    static constexpr long kFewMarked = 512;

    const int* width_;
    const int* height_;
    T* cells_ = nullptr;
    int rows_ = 0;
    int cols_ = 0;
    int pending_ = -1;
    T sink_ = T();
    // Outside the map: the common value, the second value and its bits (`marked_` of them set), the rest one by one.
    T common_ = T();
    T second_ = T();
    long marked_ = 0;
    std::vector<unsigned char> marks_;
    std::map<int, T> others_;
};

} // namespace classic
