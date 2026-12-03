// Disassembles + creates + decompiles the vtable-only function scListPtr::Update at 0x00507670
// (Ghidra's auto-analysis skipped it because it is only referenced from a vtable). Dumps the
// instruction listing and the decompiled C to the Console so it can be pasted back for reconstruction.
//
// Run: Ghidra -> Window -> Script Manager -> (add this folder via the green "+" / Manage Script
// Directories if needed) -> select DisassembleUpdate -> Run. Output appears in the Console window.
//
//@category Analysis
//@menupath Tools.Decomp.Disassemble Update

import ghidra.app.script.GhidraScript;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.program.model.address.Address;
import ghidra.program.model.address.AddressSet;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.InstructionIterator;

public class DisassembleUpdate extends GhidraScript {

    // scListPtr::Update — entry and last byte (RET 0x8 is the 3 bytes at 0x0050771c).
    private static final long START = 0x00507670L;
    private static final long END   = 0x0050771eL;

    @Override
    public void run() throws Exception {
        Address start = toAddr(START);
        Address end   = toAddr(END);
        AddressSet range = new AddressSet(start, end);

        // 1) Disassemble, restricted to the function's byte range (followFlow = true).
        DisassembleCommand dis = new DisassembleCommand(start, range, true);
        boolean ok = dis.applyTo(currentProgram, monitor);
        println("disassemble ok=" + ok + "  " + dis.getStatusMsg());

        // 2) Create the function if it does not already exist.
        Function f = getFunctionAt(start);
        if (f == null) {
            CreateFunctionCmd cf = new CreateFunctionCmd(start);
            cf.applyTo(currentProgram, monitor);
            f = getFunctionAt(start);
        }
        if (f == null) {
            f = getFunctionContaining(start);
        }
        println("function = " + (f == null ? "NULL" : f.getName() + " @ " + f.getEntryPoint()
                + "  body=" + f.getBody()));

        // 3) Dump the instruction listing for the range.
        println("---- LISTING ----");
        InstructionIterator it = currentProgram.getListing().getInstructions(range, true);
        int n = 0;
        while (it.hasNext()) {
            Instruction ins = it.next();
            println(ins.getAddress() + ":  " + ins.toString());
            n++;
        }
        println("(" + n + " instructions)");

        // 4) Decompile and print the C.
        if (f != null) {
            println("---- DECOMPILE ----");
            DecompInterface decomp = new DecompInterface();
            try {
                decomp.openProgram(currentProgram);
                DecompileResults res = decomp.decompileFunction(f, 60, monitor);
                if (res != null && res.decompileCompleted()) {
                    println(res.getDecompiledFunction().getC());
                } else {
                    println("decompile failed: " + (res == null ? "null" : res.getErrorMessage()));
                }
            } finally {
                decomp.dispose();
            }
        }
        println("---- DONE ----");
    }
}
