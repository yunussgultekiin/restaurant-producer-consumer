# Restaurant Producer–Consumer

A C++20 simulation of a restaurant kitchen built on the producer–consumer (bounded buffer) problem: 2 waiter threads add orders to a 5-slot buffer and 3 chef threads take and prepare them.

[![CI](https://github.com/yunussgultekiin/restaurant-producer-consumer/actions/workflows/ci.yml/badge.svg)](https://github.com/yunussgultekiin/restaurant-producer-consumer/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

## Highlights

- **Semaphores for capacity, a mutex for access.** `emptySlots` and `fullSlots` counting semaphores block waiters on a full buffer and chefs on an empty one. A mutex guards the slots and the `head`/`tail` indices.
- **Unsafe mode.** `--mode unsafe` removes only the mutex. Two waiters then write into the same slot and an order is lost, which the program detects and reports.
- **Self-verifying runs.** Every run checks for lost, duplicate and empty-slot reads and exits with `0` (passed), `1` (failed) or `2` (usage error).
- **ThreadSanitizer.** Safe mode runs without a single warning. Unsafe mode is reported as a data race on exactly the lines the mutex protects.
- **Clean shutdown.** A `Manager` adds one closing ticket per chef (poison pill), and a watchdog stops the chefs if a ticket is lost, so no run can hang.

## How It Works

```mermaid
flowchart TD
    w1["Waiter-1"]
    w2["Waiter-2"]
    manager["Manager<br/>3 closing tickets"]
    buffer["OrderBuffer<br/>5-slot circular buffer<br/>emptySlots = 5, fullSlots = 0, mutex"]
    c1["Chef-1"]
    c2["Chef-2"]
    c3["Chef-3"]

    w1 -->|push| buffer
    w2 -->|push| buffer
    manager -.->|"push(ShiftEnd)"| buffer
    buffer -->|pop| c1
    buffer -->|pop| c2
    buffer -->|pop| c3
```

`push` and `pop` in `src/order_buffer.cpp` follow the classic order:

| Step | `push` (Waiter) | `pop` (Chef) |
|---|---|---|
| 1 | Acquire `emptySlots` | Acquire `fullSlots` |
| 2 | Lock the mutex | Lock the mutex |
| 3 | Write the order at `tail`, advance `tail` | Read the order at `head`, clear the slot, advance `head` |
| 4 | Unlock the mutex | Unlock the mutex |
| 5 | Release `fullSlots` | Release `emptySlots` |

The semaphore is acquired before the mutex. The other order deadlocks: a waiter holding the mutex while it waits on a full buffer would stop every chef from freeing a slot.

- **Orders.** Each waiter waits a random interval, picks a dish from the menu and takes an order number from a `std::atomic<int>` counter.
- **Preparation.** A chef sleeps for the dish's preparation time multiplied by the scenario's factor.
- **Shutdown.** When both waiters are done, the `Manager` pushes 3 `ShiftEnd` tickets. Each chef leaves after taking one. Tickets travel through the same FIFO buffer, so every order placed before them is taken first.
- **Watchdog.** `Simulation` checks the chefs every 100 ms. After 2 s without activity it sends them a stop request and records a forced shutdown. `std::counting_semaphore` has no `std::stop_token` support, so waits use `try_acquire_for` in 50 ms steps.
- **Shared records.** `OrderLedger` and `EventLog` each have their own mutex.

### Unsafe Mode

With `--mode unsafe`, `enterCriticalSection()` returns an unlocked `std::unique_lock`. The semaphores keep counting slots correctly, but nothing protects `slots_`, `head_` and `tail_`. A 30 ms delay inside the critical section (`kSlipWriteTime`) widens the race window, so the race shows up in almost every run. This mode is undefined behavior by design and exists only for the demonstration.

## Scenarios

| Scenario | Order interval | Preparation factor | Expected behavior |
|---|---|---:|---|
| `balanced` | 150–300 ms | 1.0 | Production and consumption rates are close |
| `rush` | 40–100 ms | 1.5 | Fast waiters, slow chefs: the buffer fills up and waiters block |
| `quiet` | 600–1000 ms | 0.4 | Slow waiters, fast chefs: the buffer drains and chefs block |

| Dish | Base preparation time |
|---|---:|
| Lahmacun | 350 ms |
| Adana Kebab | 650 ms |
| Lentil Soup | 250 ms |
| Stuffed Eggplant | 550 ms |
| Minced Meat Pide | 450 ms |
| Kunefe | 400 ms |

## Results

Runs of `./demo.sh` with seed 42, built with Clang 21.1.8 on Ubuntu 26.04 (WSL). The full outputs are in [`logs/`](logs/). Timing depends on the scheduler, so numbers can shift slightly between runs.

| Metric | Stage 1 | Stage 2 | Stage 3 | Stage 4 |
|---|---|---|---|---|
| Scenario / mode | balanced / safe | rush / safe | quiet / safe | rush / unsafe |
| Expected / delivered | 12 / 12 | 16 / 16 | 8 / 8 | 16 / 15 |
| Lost orders | 0 | 0 | 0 | 1 |
| Peak occupancy | 4/5 | 5/5 | 2/5 | 4/5 |
| Average wait in buffer | 0.14 s | 0.81 s | 0.03 s | 0.71 s |
| Waiter blocking | 0 times, 0.00 s | 8 times, 2.65 s | 0 times, 0.00 s | 8 times, 2.32 s |
| Chef blocking | 7 times, 1.11 s | 3 times, 0.41 s | 10 times, 8.85 s | 3 times, 0.38 s |
| Result | PASSED | PASSED | PASSED | FAILED |

- **Rush hour fills the buffer.** Waiters wait on `emptySlots`, and each one wakes up as soon as a chef frees a slot.
- **Quiet hour drains it.** Chefs spend most of the run waiting on `fullSlots`. Chef-2 never got an order: semaphores do not promise fairness between waiting threads.
- **Without the mutex an order is lost.** At 0.18 s Waiter-1 writes `#03` to slot 2. Before it advances `tail`, Waiter-2 reads the same `tail` and writes `#04` to slot 2 at 0.20 s, so `#03` is never delivered.
- **ThreadSanitizer (stage 5).** 0 warnings in safe mode. In unsafe mode 6 warnings, at `src/order_buffer.cpp` lines 50, 53, 70 and 71, where `tail_`, the slot and `head_` are accessed.

## Getting Started

### Requirements

- Linux (developed on Ubuntu 26.04 under WSL)
- A C++20 compiler with `<format>` support: Clang 18+ or GCC 13+
- CMake 3.20+

### Build

```bash
cmake -S . -B build -DCMAKE_CXX_COMPILER=clang++
cmake --build build

# ThreadSanitizer build, used by stage 5
cmake -S . -B build-tsan -DCMAKE_CXX_COMPILER=clang++ -DENABLE_TSAN=ON
cmake --build build-tsan
```

### Run

```bash
./build/restaurant --scenario rush --orders 8 --seed 42
./build/restaurant --scenario rush --orders 8 --seed 42 --mode unsafe
```

| Option | Values | Default |
|---|---|---|
| `--orders N` | 1–50, orders per waiter | 6 |
| `--seed S` | random seed | 42 |
| `--scenario` | `balanced`, `rush`, `quiet` | `balanced` |
| `--mode` | `safe`, `unsafe` | `safe` |

### Demo

`demo.sh` builds both binaries if they are missing and runs the five stages with seed 42.

```bash
./demo.sh            # all stages, waiting for Enter between them
./demo.sh stage 4    # one stage
./demo.sh list       # list the stages
./demo.sh build      # rebuild both binaries (CXX=g++ ./demo.sh build to change the compiler)
```

| Stage | Command | Shows |
|---|---|---|
| 1 | `--scenario balanced --orders 6` | Normal flow |
| 2 | `--scenario rush --orders 8` | Waiters blocking on `emptySlots` |
| 3 | `--scenario quiet --orders 4` | Chefs blocking on `fullSlots` |
| 4 | `--scenario rush --orders 8 --mode unsafe` | Lost orders without the mutex |
| 5 | ThreadSanitizer, `safe` and `unsafe` | No race in safe mode, data races in unsafe mode |

## Continuous Integration

`.github/workflows/ci.yml` runs on every push and pull request:

- builds with GCC and Clang with `-Werror`;
- runs all three scenarios in safe mode and expects exit code 0;
- runs unsafe mode and expects verification to fail (exit code 1);
- checks that invalid arguments exit with code 2;
- builds with ThreadSanitizer, expects no data race in safe mode and a reported data race in unsafe mode.

## Project Structure

```text
.
├── .github/workflows/ci.yml   build, scenario and ThreadSanitizer checks
├── logs/                      outputs of the runs used in the results
├── src/
│   ├── domain.hpp             constants, menu, orders, tickets and scenario timings
│   ├── order_buffer.hpp/.cpp  bounded buffer with two semaphores and a mutex
│   ├── staff.hpp/.cpp         Waiter, Chef and Manager
│   ├── simulation.hpp/.cpp    threads, shutdown and watchdog
│   ├── order_ledger.hpp/.cpp  delivery records, verification counters and statistics
│   ├── event_log.hpp/.cpp     timestamped terminal output and buffer view
│   └── main.cpp               command line, summary, verification and exit code
├── CMakeLists.txt
├── demo.sh                    five-stage presentation demo
└── LICENSE
```

## Limitations

- **Simulated work.** Taking and preparing orders is modelled with `sleep`.
- **Timing varies.** The scheduler decides which thread runs, so the same seed can give slightly different event orders and timings.
- **No fairness.** Semaphores do not guarantee which waiting thread wakes up first.
- **Unsafe mode is undefined behavior.** The lost order is the usual outcome, but the exact failure can change from run to run.

## License

Released under the [MIT License](LICENSE).
