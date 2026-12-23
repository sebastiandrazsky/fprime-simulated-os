// ======================================================================
// \title fprime-simulated-os/Os/Simulated/test/ut/TraceJudge.hpp
// \brief checks a trace against the rules of the execution model
//
// Knows the model and the format of the trace from docs/sdd.md and shares no code with the kernel.
// ======================================================================
#ifndef OS_SIMULATED_TEST_TRACEJUDGE_HPP
#define OS_SIMULATED_TEST_TRACEJUDGE_HPP

#include <Fw/FPrimeBasicTypes.hpp>
#include <algorithm>
#include <map>
#include <sstream>
#include <string>
#include <vector>

class TraceJudge {
  public:
    explicit TraceJudge(const std::string& trace) {
        std::istringstream lines(trace);
        std::string line;
        (void)std::getline(lines, line);
        std::istringstream header(line);
        std::string letter;
        U64 version = 0;
        header >> letter >> version >> m_cores >> m_limit >> m_mode;
        this->expect((letter == "H") && (version == 3) && (m_cores > 0), "header");
        while (m_verdict.empty() && std::getline(lines, line)) {
            std::istringstream fields(line);
            this->judge(fields);
            if (!m_verdict.empty()) {
                m_verdict += ": " + line;
            }
        }
        this->expect(m_ended, "no last line");
    }

    //! \return the first violation, or an empty string
    const std::string& verdict() const { return m_verdict; }

  private:
    static constexpr U32 OUTSIDE = 256;
    static constexpr I64 NOWHERE = -1;

    struct Task {
        U32 priority = 0;
        enum { READY, BLOCKED, DONE } state = READY;
        I64 core = NOWHERE;
        bool stepping = false;  //!< Between a charge and the end of the step
        U64 charge = 0;
        U64 received = 0;
        I64 place = 0;       //!< Order among equals
        I64 lostPlace = 0;   //!< Place before the task lost its core, until the cores are judged
        bool fresh = false;  //!< Got its core since the cores were judged
        std::string letter;  //!< What the task waits for
        U64 object = 0;
        U64 deadline = 0;      //!< 0 if there is none
        std::string mustCall;  //!< The next call, if a wait prescribes it
        U64 mustCallOn = 0;
    };

    void expect(bool condition, const char* rule) {
        if (!condition && m_verdict.empty()) {
            m_verdict = rule;
        }
    }

    bool isOutside(const Task& task) const { return (m_mode == "shared") && (task.priority == OUTSIDE); }

    U32 urgency(U32 number) const {
        if (m_mode == "shared") {
            return 0;
        }
        U32 highest = m_tasks.at(number).priority;
        for (const auto& waiter : m_tasks) {
            const Task& task = waiter.second;
            if ((task.state == Task::BLOCKED) && (task.letter == "L")) {
                const auto owner = m_owners.find(task.object);
                if ((owner != m_owners.end()) && (owner->second == number)) {
                    highest = std::max(highest, this->urgency(waiter.first));
                }
            }
        }
        return highest;
    }

    //! The most urgent ready tasks are on the cores, and no core is idle while a task is ready
    void judgeCores() {
        U32 busy = 0;
        U32 leastOn = OUTSIDE;
        U32 mostOff = 0;
        bool waiting = false;
        for (const auto& entry : m_tasks) {
            const Task& task = entry.second;
            if (task.state != Task::READY) {
                continue;
            }
            if (this->isOutside(task)) {
                this->expect(task.core == static_cast<I64>(m_cores), "ground station without its core");
            } else if (task.core != NOWHERE) {
                busy++;
                leastOn = std::min(leastOn, this->urgency(entry.first));
            } else {
                waiting = true;
                mostOff = std::max(mostOff, this->urgency(entry.first));
            }
        }
        this->expect(!waiting || (busy == m_cores), "idle core while a task is ready");
        this->expect(!waiting || (mostOff <= leastOn), "less urgent task on a core");
        if (m_mode == "fifo") {
            this->judgePlaces();
        }
        for (auto& entry : m_tasks) {
            entry.second.fresh = false;
            entry.second.lostPlace = 0;
        }
    }

    //! No task got a core before an equal one that was ahead of it, or kept it when that one had to go
    void judgePlaces() {
        for (const auto& on : m_tasks) {
            for (const auto& off : m_tasks) {
                if ((on.second.core == NOWHERE) || (off.second.state != Task::READY) || (off.second.core != NOWHERE) ||
                    (this->urgency(on.first) != this->urgency(off.first))) {
                    continue;
                }
                this->expect(!on.second.fresh || (on.second.place < off.second.place), "not the first of its equals");
                this->expect((off.second.lostPlace == 0) || (on.second.place < off.second.lostPlace),
                             "not the last of its equals lost its core");
            }
        }
    }

    //! The task is the most urgent of those that wait for the same, and in the mode `fifo` waits longest of its equals
    void judgeChoice(U32 number) {
        const Task& task = m_tasks[number];
        for (const auto& other : m_tasks) {
            if ((other.first != number) && (other.second.state == Task::BLOCKED) &&
                (other.second.letter == task.letter) && (other.second.object == task.object)) {
                const U32 mine = this->urgency(number);
                const U32 theirs = this->urgency(other.first);
                this->expect(
                    (mine > theirs) || ((mine == theirs) && ((m_mode != "fifo") || (task.place < other.second.place))),
                    "wrong waiter was woken");
            }
        }
    }

    bool isWaiting(const std::string& letter, U64 object) const {
        return std::any_of(m_tasks.begin(), m_tasks.end(), [&](const std::pair<const U32, Task>& entry) {
            return (entry.second.state == Task::BLOCKED) && (entry.second.letter == letter) &&
                   (entry.second.object == object);
        });
    }

    //! Nobody was left asleep by the last call
    void judgeWakeUps() {
        this->expect(!m_mustWakeOne, "nobody was woken");
        if (m_call == "A") {
            this->expect(!this->isWaiting("W", m_callObject), "not everybody was woken");
        } else if (m_call == "X") {
            this->expect(!this->isWaiting("J", m_callObject), "not everybody was woken");
        }
    }

    void move(U64 time) {
        this->judgeCores();
        this->judgeWakeUps();
        U64 next = ~static_cast<U64>(0);
        for (const auto& entry : m_tasks) {
            const Task& task = entry.second;
            if (task.core != NOWHERE) {
                this->expect(task.stepping, "time moves without a charge");
                next = std::min(next, m_time + task.charge - task.received);
            } else if ((task.state == Task::BLOCKED) && (task.deadline != 0)) {
                next = std::min(next, task.deadline);
            }
        }
        this->expect(time == next, "time does not move to the next end of a charge or deadline");
        for (auto& entry : m_tasks) {
            entry.second.received += (entry.second.core != NOWHERE) ? (time - m_time) : 0;
        }
        m_time = time;
    }

    void judge(std::istringstream& fields) {
        U64 sequence = 0;
        U64 time = 0;
        U32 number = 0;
        std::string event;
        std::string first;
        fields >> sequence >> time >> number >> event >> first;
        this->expect(!m_ended && (sequence == ++m_sequence) && (time >= m_time), "sequence");
        if (time > m_time) {
            this->move(time);
        }
        if (event == "new") {
            this->expect((m_tasks.count(number) == 0) && ((m_call == "S") ? (m_callObject == number) : (time == 0)),
                         "new task");
            m_tasks[number].priority = static_cast<U32>(std::stoul(first));
            m_tasks[number].place = ++m_back;
            return;
        }
        this->expect(m_tasks.count(number) == 1, "unknown task");
        Task& task = m_tasks[number];
        U64 object = 0;
        std::string deadline;
        fields >> object >> deadline;
        this->expect((m_mustOwn == 0) || ((m_mustOwn == number) && (event == "own")), "woken without the mutex");
        m_mustOwn = 0;
        const U64 value = (first.find_first_not_of("0123456789") == std::string::npos) ? std::stoull(first) : 0;
        if (event == "charge") {
            this->expect(!task.stepping && (task.state != Task::DONE), "charge within a step");
            this->expect((value <= m_limit) && ((value == 0) || (task.priority != OUTSIDE)), "limit of the charge");
            task.stepping = true;
            task.charge = value;
            task.received = 0;
        } else if (event == "on") {
            const auto isThere = [&](const std::pair<const U32, Task>& entry) {
                return entry.second.core == static_cast<I64>(value);
            };
            this->expect((task.state == Task::READY) && (task.core == NOWHERE), "task cannot get a core");
            this->expect(std::none_of(m_tasks.begin(), m_tasks.end(), isThere), "core is busy");
            this->expect(this->isOutside(task) ? (value == m_cores) : (value < m_cores), "wrong core");
            task.core = static_cast<I64>(value);
            task.fresh = true;
        } else if (event == "off") {
            this->expect((task.core == static_cast<I64>(value)), "task is not on this core");
            task.core = NOWHERE;
            task.lostPlace = task.place;
            task.place = --m_front;
        } else if (event == "op") {
            this->judgeCores();
            this->judgeWakeUps();
            this->expect((task.core != NOWHERE) && task.stepping && (task.received == task.charge), "charge");
            this->expect(!m_mustBlock, "call without its wait");
            task.stepping = false;
            if (first != "R") {
                this->expect(task.mustCall.empty() || ((task.mustCall == first) && (task.mustCallOn == object)),
                             "wrong call after a wait");
                task.mustCall.clear();
            }
            m_mustBlock = (first == "L") || (first == "D");
            m_caller = number;
            m_call = first;
            m_callObject = object;
            m_callTime = time;
            m_mustWakeOne =
                ((first == "N") && this->isWaiting("W", object)) || ((first == "P") && this->isWaiting("G", object));
            if (first == "X") {
                task.state = Task::DONE;
                task.core = NOWHERE;
            }
        } else if (event == "block") {
            this->expect(task.state == Task::READY, "blocked task blocks");
            this->expect((m_caller == number) && (m_call == first) && (m_callObject == object), "block");
            this->expect((first != "L") || (m_owners.count(object) == 1), "wait for a free mutex");
            this->expect((first != "D") || (std::stoull(deadline) == (time + object)), "length of a delay");
            m_mustBlock = false;
            task.place = ++m_back;
            if (first == "W") {
                task.mustCall = "L";
                task.mustCallOn = m_freed;
            } else if (first == "G") {
                task.mustCall = "G";
                task.mustCallOn = object;
            }
            task.state = Task::BLOCKED;
            task.core = NOWHERE;
            task.letter = first;
            task.object = object;
            task.deadline = (deadline == "-") ? 0 : std::stoull(deadline);
        } else if (event == "ready") {
            this->expect(task.state == Task::BLOCKED, "task was not blocked");
            this->expect((first == "t") ? (time == task.deadline) : ((value == m_caller) && (time == m_callTime)),
                         "cause of a wake-up");
            if (first != "t") {
                static const std::map<std::string, std::string> CAUSES = {
                    {"L", "UW"}, {"W", "NA"}, {"G", "P"}, {"J", "X"}, {"I", "I"}};
                const auto cause = CAUSES.find(task.letter);
                this->expect((cause != CAUSES.end()) && (cause->second.find(m_call) != std::string::npos) &&
                                 ((task.letter == "L") ? (m_freed == task.object) : (m_callObject == task.object)),
                             "a call of another kind woke the task");
                this->judgeChoice(number);
            }
            task.state = Task::READY;
            task.place = ++m_back;
            m_mustOwn = (task.letter == "L") ? number : 0;
            m_mustWakeOne = false;
        } else if (event == "own") {
            this->expect((task.state == Task::READY) && (m_owners.count(value) == 0), "mutex has an owner");
            m_owners[value] = number;
            m_mustBlock = false;
        } else if (event == "free") {
            this->expect((m_owners.count(value) == 1) && (m_owners[value] == number), "mutex of another task");
            m_owners.erase(value);
            m_freed = value;
            m_mustWakeOne = this->isWaiting("L", value);
        } else if (event == "end") {
            this->expect(value == sequence, "number of events");
            m_ended = true;
        } else {
            this->expect(false, "unknown event");
        }
    }

    U32 m_cores = 0;
    U64 m_limit = 0;
    std::string m_mode;
    std::map<U32, Task> m_tasks;
    std::map<U64, U32> m_owners;  //!< Owner of each mutex that has one
    U64 m_sequence = 0;
    U64 m_time = 0;
    U32 m_caller = 0;  //!< Task, letter, object and time of the last end of a step
    std::string m_call;
    U64 m_callObject = 0;
    U64 m_callTime = 0;
    U64 m_freed = 0;  //!< The mutex released last
    I64 m_front = 0;
    I64 m_back = 0;
    bool m_mustWakeOne = false;
    bool m_mustBlock = false;  //!< The last call has to be followed by a wait or a mutex
    U32 m_mustOwn = 0;         //!< Task that was given a mutex while it waited
    bool m_ended = false;
    std::string m_verdict;
};

#endif  // OS_SIMULATED_TEST_TRACEJUDGE_HPP
