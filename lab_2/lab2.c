#define _POSIX_C_SOURCE 200809L
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    int *a;               // массив (размер - степень двойки) 
    size_t n;             // размер массива 
    int nthreads;         // число потоков 
    int id;               // номер потока 
    pthread_barrier_t *barrier;
} task_t;

static inline void cmp_swap(int *a, size_t i, size_t j) {
    if (a[i] > a[j]) {
        int t = a[i];
        a[i] = a[j];
        a[j] = t;
    }
}

static void *worker(void *arg) {
    task_t *t = (task_t *)arg;
    int *a = t->a;
    size_t n = t->n;

    size_t chunk = (n + t->nthreads - 1) / t->nthreads;
    size_t lo = (size_t)t->id * chunk;
    size_t hi = lo + chunk;
    if (lo > n) lo = n;
    if (hi > n) hi = n;

    for (size_t p = 1; p < n; p <<= 1) {         
        for (size_t k = p; k >= 1; k >>= 1) {   
            size_t off = k % p;
            for (size_t x = lo; x < hi; x++) {
                if (x < off) continue;
                if (((x - off) % (2 * k)) >= k) continue;
                if (x + k >= n) continue;
                if (x / (2 * p) != (x + k) / (2 * p)) continue;
                cmp_swap(a, x, x + k);
            }
            pthread_barrier_wait(t->barrier);
        }
    }
    return NULL;
}

static int batcher_sort(int *arr, size_t n, int nthreads) {
    if (n < 2) return 0;

    size_t m = 1;
    while (m < n) m <<= 1;

    int *a = arr;
    if (m != n) {
        a = malloc(m * sizeof(int));
        if (!a) return -1;
        for (size_t i = 0; i < n; i++) a[i] = arr[i];
        for (size_t i = n; i < m; i++) a[i] = INT_MAX;
    }

    if ((size_t)nthreads > m / 2) nthreads = (int)(m / 2); 
    if (nthreads < 1) nthreads = 1;

    pthread_barrier_t barrier;
    pthread_barrier_init(&barrier, NULL, nthreads);

    pthread_t *th = malloc(nthreads * sizeof(pthread_t));
    task_t *tasks = malloc(nthreads * sizeof(task_t));
    if (!th || !tasks) { free(th); free(tasks); if (a != arr) free(a); pthread_barrier_destroy(&barrier); return -1; }

    int created = 0;
    for (int i = 0; i < nthreads; i++) {
        tasks[i] = (task_t){ a, m, nthreads, i, &barrier };
        if (i == 0) continue;  
        if (pthread_create(&th[i], NULL, worker, &tasks[i]) != 0) {
            fprintf(stderr, "Не удалось создать поток %d\n", i);
            exit(EXIT_FAILURE); 
        }
        created++;
    }
    worker(&tasks[0]); 
    for (int i = 1; i <= created; i++) pthread_join(th[i], NULL);

    pthread_barrier_destroy(&barrier);
    free(th);
    free(tasks);

    if (a != arr) {
        for (size_t i = 0; i < n; i++) arr[i] = a[i];
        free(a);
    }
    return 0;
}

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}


int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Использование: %s <размер_массива> <число_потоков> [seed]\n", argv[0]);
        return 1;
    }
    size_t n = strtoull(argv[1], NULL, 10);
    int nthreads = atoi(argv[2]);
    unsigned seed = (argc > 3) ? (unsigned)strtoul(argv[3], NULL, 10) : (unsigned)time(NULL);
    if (n == 0) {
        fprintf(stderr, "Размер массива должен быть положительным\n");
        return 1;
    }

    if (nthreads < 1) {
        nthreads = sysconf(_SC_NPROCESSORS_ONLN);
    }

    int *a = malloc(n * sizeof(int));
    int *ref = malloc(n * sizeof(int));
    if (!a || !ref) { fprintf(stderr, "Недостаточно памяти\n"); return 1; }

    srand(seed);
    for (size_t i = 0; i < n; i++) a[i] = ref[i] = rand() % 1000000;

    if (n <= 32) {
        printf("До:    ");
        for (size_t i = 0; i < n; i++) printf("%d ", a[i]);
        printf("\n");
    }

    double t0 = now_sec();
    if (batcher_sort(a, n, nthreads) != 0) {
        fprintf(stderr, "Ошибка сортировки\n");
        return 1;
    }
    double t1 = now_sec();

    if (n <= 32) {
        printf("После: ");
        for (size_t i = 0; i < n; i++) printf("%d ", a[i]);
        printf("\n");
    }

    printf("n = %zu, потоков = %d, время работы = %.4f с\n",
           n, nthreads, t1 - t0);

    free(a);
    free(ref);
    return 0;
}
