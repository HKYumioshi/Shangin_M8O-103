#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

typedef enum allocator_fit_mode {
    ALLOCATOR_FIT_MODE_FIRST,
    ALLOCATOR_FIT_MODE_BEST,
    ALLOCATOR_FIT_MODE_WORST
} allocator_fit_mode;

typedef void *(*allocate_implementation)(void *buffer, size_t block_size);
typedef void (*deallocate_implementation)(void *buffer, void *to_deallocate);

typedef enum allocator_block_state {
    ALLOCATOR_BLOCK_STATE_ANCILLARY,
    ALLOCATOR_BLOCK_STATE_OCCUPIED
} allocator_block_state;

typedef void *allocator_context;
typedef void *allocator_block;

typedef struct Block {
    size_t size;              
    size_t used;              
    struct Block *next;       
    allocator_context owner;  
} Block;

typedef struct {
    size_t size;
    Block *first_free;
    allocator_fit_mode mode;
    allocator_context parent;
    allocate_implementation allocate;
    deallocate_implementation release;
} Manager;

static int valid_mode(allocator_fit_mode mode) {
    return mode == ALLOCATOR_FIT_MODE_FIRST || mode == ALLOCATOR_FIT_MODE_BEST ||
           mode == ALLOCATOR_FIT_MODE_WORST;
}

int allocator_set_fit_mode(allocator_context target, allocator_fit_mode to_set) {
    Manager *m = target;
    if (m == NULL || !valid_mode(to_set))
        return 1;

    m->mode = to_set;
    return 0;
}

int allocator_init(allocator_context init_context, allocator_context *to_init,
                   allocate_implementation allocate, deallocate_implementation deallocate,
                   size_t available_space_size, allocator_fit_mode initial_fit_mode) {
    if (to_init == NULL || !valid_mode(initial_fit_mode) || available_space_size == 0 ||
        available_space_size > SIZE_MAX - sizeof(Manager) - sizeof(Block))
        return 1;

    size_t total = sizeof(Manager) + sizeof(Block) + available_space_size;
    Manager *m;
    if (init_context == NULL) {
        m = malloc(total);
    } else {
        if (allocate == NULL || deallocate == NULL)
            return 1;
        m = allocate(init_context, total);
    }
    if (m == NULL)
        return 1;

    m->mode = initial_fit_mode;
    m->parent = init_context;
    m->allocate = allocate;
    m->release = deallocate;
    m->size = available_space_size;

    Block *first = (Block *)(m + 1);
    first->size = available_space_size;
    first->used = 0;
    first->owner = NULL;
    first->next = NULL;
    m->first_free = first;
    *to_init = m;
    return 0;
}

int allocator_deinit(allocator_context *to_deinit) {
    if (to_deinit == NULL || *to_deinit == NULL)
        return 1;

    Manager *m = *to_deinit;
    if (m->parent == NULL)
        free(m);
    else
        m->release(m->parent, m);

    *to_deinit = NULL;
    return 0;
}

int allocator_malloc(allocator_context context, size_t block_size,
                     allocator_block *result_target) {
    Manager *m = context;
    if (m == NULL || result_target == NULL || block_size == 0)
        return 1;

    Block *chosen = NULL;
    Block *before = NULL;
    Block *prev = NULL;

    for (Block *b = m->first_free; b != NULL; b = b->next) {
        if (b->size >= block_size) {
            if (chosen == NULL ||
                (m->mode == ALLOCATOR_FIT_MODE_BEST && b->size < chosen->size) ||
                (m->mode == ALLOCATOR_FIT_MODE_WORST && b->size > chosen->size)) {
                chosen = b;
                before = prev;
            }
            if (m->mode == ALLOCATOR_FIT_MODE_FIRST)
                break;
        }
        prev = b;
    }
    if (chosen == NULL)
        return 1;

    size_t n = block_size;
    while (n % 16 != 0)
        n++;

    char *data = (char *)(chosen + 1);
    Block *next = chosen->next;

    if (chosen->size > n + sizeof(Block)) {
        Block *rest = (Block *)(data + n);
        rest->size = chosen->size - n - sizeof(Block);
        rest->used = 0;
        rest->owner = NULL;
        rest->next = next;
        chosen->size = n;
        next = rest;
    }

    if (before == NULL)
        m->first_free = next;
    else
        before->next = next;

    chosen->used = block_size;
    chosen->owner = m;
    chosen->next = NULL;
    *result_target = data;
    return 0;
}

static Block *next_block(Manager *m, Block *b) {
    char *end = (char *)(m + 1) + sizeof(Block) + m->size;
    char *p = (char *)(b + 1) + b->size;
    if (p == end)
        return NULL;
    return (Block *)p;
}

int allocator_free(allocator_context context, allocator_block *to_deallocate) {
    Manager *m = context;
    if (m == NULL || to_deallocate == NULL || *to_deallocate == NULL)
        return 1;

    Block *left = NULL;
    Block *b = (Block *)(m + 1);
    while (b != NULL && (void *)(b + 1) != *to_deallocate) {
        if (b->owner == NULL)
            left = b;  
        b = next_block(m, b);
    }
    if (b == NULL || b->owner != m)
        return 1;

    Block *right = m->first_free;
    if (left != NULL)
        right = left->next;
    b->used = 0;
    b->owner = NULL;
    b->next = right;
    if (left == NULL)
        m->first_free = b;
    else
        left->next = b;

    if (right != NULL && next_block(m, b) == right) {
        b->size += sizeof(Block) + right->size;
        b->next = right->next;
    }
    if (left != NULL && next_block(m, left) == b) {
        left->size += sizeof(Block) + b->size;
        left->next = b->next;
    }

    *to_deallocate = NULL;
    return 0;
}

int allocator_dump(allocator_context const custom_manager,
                   void (*block_dump_callback)(allocator_context const, void const *,
                                               size_t, allocator_block_state)) {
    Manager *m = custom_manager;
    if (m == NULL || block_dump_callback == NULL)
        return 1;

    Block *first = (Block *)(m + 1);
    char *start = (char *)(first + 1);
    for (Block *b = first; b != NULL; b = next_block(m, b)) {
        size_t offset = (char *)(b + 1) - start;
        void *address = (void *)(uintptr_t)offset;
        if (b->owner == NULL)
            block_dump_callback(m, address, b->size, ALLOCATOR_BLOCK_STATE_ANCILLARY);
        else
            block_dump_callback(m, address, b->used, ALLOCATOR_BLOCK_STATE_OCCUPIED);
    }
    return 0;
}

static void print_block(allocator_context m, const void *address, size_t size,
                        allocator_block_state state) {
    (void)m;
    printf("[0x%zx|%zu] %s\n", (size_t)(uintptr_t)address, size,
           state == ALLOCATOR_BLOCK_STATE_OCCUPIED ? "занят" : "свободен");
}

typedef struct {
    unsigned long long id;
    char name[11];
    char surname[16];
    int day, month, year;
} Person;

typedef struct {
    Person *buffer;
    size_t capacity;
    size_t size;
    allocator_context manager;
} Array;

static int older(Person a, Person b) {
    if (a.year != b.year)
        return a.year < b.year;
    if (a.month != b.month)
        return a.month < b.month;
    return a.day < b.day;
}

static int add(Array *a, Person p) {
    if (a->size == a->capacity) {
        size_t capacity = 1;
        if (a->capacity > 0) {
            if (a->capacity > SIZE_MAX / sizeof(Person) / 2)
                return 1;
            capacity = a->capacity * 2;
        }

        allocator_block memory;
        if (allocator_malloc(a->manager, capacity * sizeof(Person), &memory) != 0)
            return 1;

        Person *new_buffer = memory;
        for (size_t i = 0; i < a->size; i++)
            new_buffer[i] = a->buffer[i];

        if (a->buffer != NULL) {
            allocator_block old = a->buffer;
            allocator_free(a->manager, &old);
        }
        a->buffer = new_buffer;
        a->capacity = capacity;
    }

    size_t i = a->size;
    while (i > 0 && older(p, a->buffer[i - 1])) {
        a->buffer[i] = a->buffer[i - 1];
        i--;
    }
    a->buffer[i] = p;
    a->size++;
    return 0;
}

static void remove_id(Array *a, unsigned long long id) {
    size_t j = 0;
    for (size_t i = 0; i < a->size; i++) {
        if (a->buffer[i].id != id) {
            a->buffer[j] = a->buffer[i];
            j++;
        }
    }
    a->size = j;
}

static int read_commands(FILE *file, Array *a) {
    char command[16];
    while (fscanf(file, "%15s", command) == 1) {
        if (strcmp(command, "add") == 0) {
            Person p;
            if (fscanf(file, "%llu %10s %15s %d.%d.%d", &p.id, p.name, p.surname,
                       &p.day, &p.month, &p.year) != 6)
                return 1;
            if (add(a, p) != 0) {
                fprintf(stderr, "Не хватает памяти для увеличения массива.\n");
                return 1;
            }
        } else if (strcmp(command, "remove") == 0) {
            unsigned long long id;
            if (fscanf(file, "%llu", &id) != 1)
                return 1;
            remove_id(a, id);
        } else {
            return 1;
        }
    }
    return ferror(file);
}

static void fill_primes(int *primes) {
    int count = 0;
    for (int n = 2; count < 25; n++) {
        int d = 2;
        while (d < n && n % d != 0)
            d++;
        if (d == n)
            primes[count++] = n;
    }
}

int main(int argc, char *argv[]) {
    if (argc != 4) {
        fprintf(stderr, "Запуск: %s <байты> <first|best|worst> <файл>\n", argv[0]);
        return 1;
    }

    char *end;
    errno = 0;
    unsigned long long bytes = strtoull(argv[1], &end, 10);
    if (errno || *end != '\0' || argv[1][0] == '-' || bytes == 0 || bytes > SIZE_MAX) {
        fprintf(stderr, "Ошибка в размере памяти.\n");
        return 1;
    }

    allocator_fit_mode mode;
    if (strcmp(argv[2], "first") == 0)
        mode = ALLOCATOR_FIT_MODE_FIRST;
    else if (strcmp(argv[2], "best") == 0)
        mode = ALLOCATOR_FIT_MODE_BEST;
    else if (strcmp(argv[2], "worst") == 0)
        mode = ALLOCATOR_FIT_MODE_WORST;
    else {
        fprintf(stderr, "Выбери режим first, best или worst.\n");
        return 1;
    }

    allocator_context manager;
    if (allocator_init(NULL, &manager, NULL, NULL, bytes, mode) != 0) {
        fprintf(stderr, "Не удалось создать менеджер памяти.\n");
        return 1;
    }

    allocator_block text = NULL;
    allocator_block numbers = NULL;
    if (allocator_malloc(manager, sizeof("It works!"), &text) != 0) {
        fprintf(stderr, "Не хватает памяти для строки.\n");
        allocator_deinit(&manager);
        return 1;
    }
    strcpy(text, "It works!");

    if (allocator_malloc(manager, 25 * sizeof(int), &numbers) != 0) {
        fprintf(stderr, "Не хватает памяти для простых чисел.\n");
        allocator_free(manager, &text);
        allocator_deinit(&manager);
        return 1;
    }
    fill_primes(numbers);

    Array a = {NULL, 0, 0, manager};
    FILE *file = fopen(argv[3], "r");
    int error = 1;
    if (file == NULL) {
        perror(argv[3]);
    } else {
        error = read_commands(file, &a);
        fclose(file);
    }

    if (!error) {
        puts("Записи от старших к младшим:");
        for (size_t i = 0; i < a.size; i++) {
            Person p = a.buffer[i];
            printf("%llu %s %s %02d.%02d.%04d\n", p.id, p.name, p.surname,
                   p.day, p.month, p.year);
        }
        puts("Блоки памяти:");
        allocator_dump(manager, print_block);
    }

    allocator_block buffer = a.buffer;
    if (buffer != NULL)
        allocator_free(manager, &buffer);
    allocator_free(manager, &numbers);
    allocator_free(manager, &text);
    allocator_deinit(&manager);
    return error;
}
