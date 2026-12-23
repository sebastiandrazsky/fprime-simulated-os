// nasa/fprime#5906, WasmSequencer: a sequence ends at once because its file does not exist, and the sequencer resets
// its store. A CANCEL follows each RUN after 50 us, 100 us and so on up to 1 ms. It must not end the program.
//
// Reported failure: /Svc/WasmSequencer/WasmSequencer\.cpp:494
//
// No module is loaded, so interpreter.c takes the place of the WebAssembly interpreter and no Rust is needed.
#include "Fw/Cmd/CmdArgBuffer.hpp"
#include "Fw/Cmd/CmdString.hpp"
#include "Fw/Types/MallocAllocator.hpp"
#include "Fw/Types/String.hpp"
#include "Os/Os.hpp"
#include "Svc/WasmSequencer/WasmSequencer.hpp"

static constexpr FwOpcodeType RUN = 0;     // WasmSequencerCommands.fppi
static constexpr FwOpcodeType CANCEL = 4;  // the ID base is 0
static constexpr U32 ROUNDS = 20;
static Svc::WasmSequencer* sequencer = nullptr;

static void ignoreResponse(Fw::PassiveComponentBase*, FwIndexType, FwOpcodeType, U32, const Fw::CmdResponse&) {}

static void command(void*) {
    for (U32 i = 0; i < ROUNDS; i++) {
        Fw::CmdArgBuffer arguments;
        (void)arguments.serializeFrom(Fw::CmdStringArg("missing.wasm"));
        (void)arguments.serializeFrom(Svc::BlockState(Svc::BlockState::NO_BLOCK));
        sequencer->get_cmdIn_InputPort(0)->invoke(RUN, i, arguments);
        (void)Os::Task::delay(Fw::TimeInterval(0, (i + 1) * 50));
        Fw::CmdArgBuffer none;
        sequencer->get_cmdIn_InputPort(0)->invoke(CANCEL, i, none);
        (void)Os::Task::delay(Fw::TimeInterval(0, 50000));
    }
}

int main() {
    Os::init();
    static Fw::MallocAllocator allocator;
    static Svc::WasmSequencer component("sequencer");
    static Fw::InputCmdResponsePort responses;
    sequencer = &component;
    component.init(40, 0);
    component.setIdBase(0);
    responses.init();
    responses.addCallComp(&component, ignoreResponse);
    component.set_cmdResponseOut_OutputPort(0, &responses);
    component.configure(Svc::WasmSequencer::Config(), allocator);
    component.start(30, Os::Task::TASK_DEFAULT);

    Os::Task task;
    (void)task.start(Os::Task::Arguments(Fw::String("command"), command, nullptr, 40));
    (void)task.join();
    component.exit();
    (void)component.join();
    component.deinit();
    return 0;
}
