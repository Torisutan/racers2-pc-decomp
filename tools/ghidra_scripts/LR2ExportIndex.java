// LR2ExportIndex.java - bulk export of the CURRENT program for the LR2 SQLite index.
// Writes 4 JSONL files into <outdir> (arg 1), prefix <side> (arg 2: pc|ps2):
//   <side>_func.jsonl   {"a":entry,"s":bodySize,"n":name,"t":isThunk}
//   <side>_data.jsonl   {"a":addr,"s":len,"b":block,"ty":dataType,"n":label}      (defined data, non-string)
//   <side>_call.jsonl   {"f":callerEntry,"t":calleeEntry,"at":site}                (CALL refs, incl. computed if resolved)
//   <side>_str.jsonl    {"f":funcEntry,"sa":strAddr,"x":text}                      (string refs from code)
// Import with: python tools/lr2db.py import-ghidra <outdir> <side>
// Read-only: does not modify the program.
//@category LR2
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import ghidra.program.model.data.StringDataInstance;
import java.io.*;
import java.nio.charset.StandardCharsets;

public class LR2ExportIndex extends GhidraScript {
    private static String esc(String s) {
        if (s == null) return "null";
        StringBuilder b = new StringBuilder("\"");
        for (char c : s.toCharArray()) {
            switch (c) {
                case '"': b.append("\\\""); break;
                case '\\': b.append("\\\\"); break;
                case '\n': b.append("\\n"); break;
                case '\r': b.append("\\r"); break;
                case '\t': b.append("\\t"); break;
                default:
                    if (c < 0x20) b.append(String.format("\\u%04x", (int) c)); else b.append(c);
            }
        }
        return b.append('"').toString();
    }

    private Writer open(File dir, String name) throws IOException {
        return new BufferedWriter(new OutputStreamWriter(new FileOutputStream(new File(dir, name)), StandardCharsets.UTF_8));
    }

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 2) { printerr("usage: LR2ExportIndex <outdir> <pc|ps2>"); return; }
        File dir = new File(args[0]);
        dir.mkdirs();
        String side = args[1];
        Listing listing = currentProgram.getListing();
        FunctionManager fm = currentProgram.getFunctionManager();
        ReferenceManager rm = currentProgram.getReferenceManager();
        int nf = 0, nd = 0, nc = 0, ns = 0;

        try (Writer wf = open(dir, side + "_func.jsonl"); Writer wc = open(dir, side + "_call.jsonl");
             Writer ws = open(dir, side + "_str.jsonl")) {
            for (Function f : fm.getFunctions(true)) {
                if (monitor.isCancelled()) return;
                if (f.isExternal()) continue;
                long a = f.getEntryPoint().getOffset();
                wf.write("{\"a\":" + a + ",\"s\":" + f.getBody().getNumAddresses() + ",\"n\":" + esc(f.getName(true))
                        + ",\"t\":" + (f.isThunk() ? 1 : 0) + "}\n");
                nf++;
                for (Address src : f.getBody().getAddresses(true)) {
                    for (Reference r : rm.getReferencesFrom(src)) {
                        RefType rt = r.getReferenceType();
                        Address to = r.getToAddress();
                        if (rt.isCall()) {
                            Function g = fm.getFunctionAt(to);
                            if (g == null) g = fm.getFunctionContaining(to);
                            if (g != null && !g.isExternal()) {
                                wc.write("{\"f\":" + a + ",\"t\":" + g.getEntryPoint().getOffset() + ",\"at\":" + src.getOffset() + "}\n");
                                nc++;
                            }
                        } else if (rt.isData()) {
                            Data d = listing.getDataAt(to);
                            if (d != null && d.hasStringValue()) {
                                String txt = StringDataInstance.getStringDataInstance(d).getStringValue();
                                if (txt != null) {
                                    if (txt.length() > 300) txt = txt.substring(0, 300);
                                    ws.write("{\"f\":" + a + ",\"sa\":" + to.getOffset() + ",\"x\":" + esc(txt) + "}\n");
                                    ns++;
                                }
                            }
                        }
                    }
                }
            }
        }
        try (Writer wd = open(dir, side + "_data.jsonl")) {
            DataIterator it = listing.getDefinedData(true);
            while (it.hasNext()) {
                if (monitor.isCancelled()) return;
                Data d = it.next();
                if (d.hasStringValue()) continue;
                Address a = d.getAddress();
                String blk = currentProgram.getMemory().getBlock(a) != null ? currentProgram.getMemory().getBlock(a).getName() : null;
                Symbol s = d.getPrimarySymbol();
                wd.write("{\"a\":" + a.getOffset() + ",\"s\":" + d.getLength() + ",\"b\":" + esc(blk) + ",\"ty\":"
                        + esc(d.getDataType().getName()) + ",\"n\":" + esc(s != null ? s.getName(true) : null) + "}\n");
                nd++;
            }
        }
        println("LR2ExportIndex " + side + ": funcs=" + nf + " data=" + nd + " calls=" + nc + " strrefs=" + ns + " -> " + dir);
    }
}
