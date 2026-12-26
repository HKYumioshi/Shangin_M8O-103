#pragma once

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>

#define MAX_SIZE 7
#define LINE_LENGTH 256
#define DECIMAL_BASE 10

typedef int32_t** Matrix;

static int ParseLine(const char* line, int32_t* values) {
    int count = 0;
    const char* position = line;
    char* end_position = NULL;

    while (1) {
        long value = strtol(position, &end_position, DECIMAL_BASE);

        if (end_position == position) {
            break;
        }

        if (count >= MAX_SIZE) {
            return -1;
        }

        values[count] = (int32_t)value;
        ++count;
        position = end_position;
    }

    return count;
}

static int ReadMatrix(Matrix matrix) {
    char line[LINE_LENGTH];
    int size = 0;
    int row_count = 0;

    while ((size == 0 || row_count < size) &&
           fgets(line, LINE_LENGTH, stdin) != NULL) {

        int column_count = ParseLine(line, matrix[row_count]);

        if (column_count < 0) {
            printf("Матрица больше %dx%d\n", MAX_SIZE, MAX_SIZE);
            return 0;
        }

        if (column_count == 0) {
            continue;
        }

        if (row_count == 0) {
            size = column_count;
        } else if (column_count != size) {
            printf("Строка %d содержит %d чисел, ожидалось %d\n",
                   row_count + 1, column_count, size);
            return 0;
        }

        ++row_count;
    }

    if (size == 0 || row_count != size) {
        printf("Матрица не квадратная или ввод пуст\n");
        return 0;
    }

    return size;
}

static void PrintSpiral(Matrix matrix, int size) {
    int top = 0;
    int bottom = size - 1;
    int left = 0;
    int right = size - 1;

    while (top <= bottom && left <= right) {
        for (int i = top; i <= bottom; ++i) {
            printf("%" PRId32 " ", matrix[i][right]);
        }
        --right;

        if (left <= right) {
            for (int j = right; j >= left; --j) {
                printf("%" PRId32 " ", matrix[bottom][j]);
            }
            --bottom;
        }

        if (top <= bottom && left <= right) {
            for (int i = bottom; i >= top; --i) {
                printf("%" PRId32 " ", matrix[i][left]);
            }
            ++left;
        }

        if (top <= bottom && left <= right) {
            for (int j = left; j <= right; ++j) {
                printf("%" PRId32 " ", matrix[top][j]);
            }
            ++top;
        }
    }

    printf("\n");
}

int Task() {
    int32_t data[MAX_SIZE][MAX_SIZE];
    int32_t* rows[MAX_SIZE];

    for (int i = 0; i < MAX_SIZE; ++i) {
        rows[i] = data[i];
    }

    Matrix matrix = rows;
    int size = ReadMatrix(matrix);

    if (size == 0) {
        return EXIT_FAILURE;
    }

    PrintSpiral(matrix, size);

    return 0;
}
