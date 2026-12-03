// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace wmp_ui {

struct ColourAssignment {
    long long cost = 0;
    std::vector<std::size_t> columns;
};

// Rectangular Hungarian algorithm. Each row must have a column available.
// Dummy columns let the caller represent rows that remain unassigned.
inline ColourAssignment minimum_colour_assignment(
    const std::vector<std::vector<long long>>& costs)
{
    const auto rows = costs.size(), columns = costs.front().size();
    const long long infinity = 1LL << 60;
    std::vector<long long> row_offset(rows + 1), column_offset(columns + 1);
    std::vector<std::size_t> owner(columns + 1), previous(columns + 1);

    for (std::size_t row = 1; row <= rows; ++row) {
        owner[0] = row;
        std::size_t current = 0;
        std::vector<long long> distance(columns + 1, infinity);
        std::vector<bool> visited(columns + 1);
        do {
            visited[current] = true;
            const auto active = owner[current];
            std::size_t next = 0;
            long long delta = infinity;
            for (std::size_t column = 1; column <= columns; ++column) {
                if (visited[column]) continue;
                const auto reduced = costs[active - 1][column - 1]
                    - row_offset[active] - column_offset[column];
                if (reduced < distance[column]) {
                    distance[column] = reduced;
                    previous[column] = current;
                }
                if (distance[column] < delta) {
                    delta = distance[column];
                    next = column;
                }
            }
            for (std::size_t column = 0; column <= columns; ++column) {
                if (visited[column]) {
                    row_offset[owner[column]] += delta;
                    column_offset[column] -= delta;
                } else {
                    distance[column] -= delta;
                }
            }
            current = next;
        } while (owner[current] != 0);

        while (current != 0) {
            const auto next = previous[current];
            owner[current] = owner[next];
            current = next;
        }
    }

    ColourAssignment result;
    result.columns.resize(rows);
    for (std::size_t column = 1; column <= columns; ++column) {
        if (!owner[column]) continue;
        const auto row = owner[column] - 1;
        result.columns[row] = column - 1;
        result.cost += costs[row][column - 1];
    }
    return result;
}

} // namespace wmp_ui
