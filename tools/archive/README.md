# Archived scripts

Moved here on 23.12.2026 (owner OK): no script that stayed loads them, no live doc names them, and the journal never mentions them.
Nothing was deleted and no file was changed. They look for the project one folder up, so do not run them from here. To use one again, move
it back to `tools/`; if it needs another archived script, move that one back too.

| Script | What it did, from its own text |
|---|---|
| `alias_value.py` | how much burn-down is an alias row ACTUALLY worth? |
| `anchor_tu.py` | lock-free evidence anchor for one compiland (TU) |
| `attrib_by_dest.py` | ATTRIBUTE A DYNAMIC-INITIALIZER BODY TO A COMPILAND BY ITS DESTINATION. |
| `attrib_by_text_order.py` | ATTRIBUTE A CRT-TABLE BODY BY .text ORDER, USING THE INITIALIZER/METHOD ASYMMETRY. |
| `audit_address_views.py` | Find ONE OG address declared under SEVERAL per-TU symbol names. |
| `audit_class_siblings.py` | For a row whose method name is OURS, enumerate what the CLASS actually has. |
| `audit_data_names.py` | Which file-scope DATA names in src/ did we invent, in TUs where LR2.MAP attests names? |
| `audit_dup_ps2_name.py` | Do two rows claim the SAME PS2 function? |
| `audit_exclusion_keys.py` | Does every recorded EXCLUSION still match a real oracle symbol - or is it a DEAD KEY? |
| `audit_extent_vs_initializers.py` | Does any ROWED function's recorded extent SWALLOW a dynamic-initializer body? |
| `audit_fold_hub.py` | Characterise an ICF FOLD HUB: who calls it, how many copies exist, and which PS2 header inline the oracle catalogue puts in the sa |
| `audit_golden_extents.py` | Do every golden still pin the exact byte extent its status.json row claims? |
| `audit_golden_ownership.py` | Golden-ownership census: does every byte-identity claim have a file, and does every file have a row that vouches for it? |
| `audit_golden_paths.py` | Do the ledger's golden PATHS and the goldens on DISK agree? |
| `audit_goldens.py` | Does every byte-match claim have its golden file, and does every golden have a row? |
| `audit_header_names.py` | catch INVENTED function names declared in include/*.h. |
| `audit_header_vs_ledger.py` | find header declarations whose NAME contradicts the row's ps2_name. |
| `audit_initializer_named_as_method.py` | Is any row that the CRT calls as a dynamic initializer NAMED as a class method? |
| `audit_measured_absence.py` | RE-CHECK EVERY "NO ORACLE NAME -- MEASURED" ROW AGAINST A CORRECT FREE-LIST TEST. |
| `audit_name_address_join.py` | Mechanize "join name -> class -> ADDRESS": does every row's ps2_name agree with LR2.MAP's ADDRESSED table, and does the row's ps2_ |
| `audit_open_holds.py` | Which rows record an EXPLICIT HOLD, and is the address it names still open? |
| `audit_open_items_with_packets.py` | Which OPEN queue items already have a dedicated evidence packet on disk? |
| `audit_ps2_addr_collisions.py` | Are two ledger rows claiming the SAME PS2 symbol? |
| `audit_row_fields.py` | Three cheap row-field integrity checks, each calibrated on the byte-DONE population. |
| `audit_stale_open_claims.py` | Find ledger sentences that call a symbol OPEN which is no longer open. |
| `audit_tiny_bodies.py` | ENUMERATE every tiny function body in .text, so an ABSENCE can be argued whole-image. |
| `audit_unrowed_mentions.py` | Report addresses cited in status.json prose that have NO row of their own. |
| `audit_v1_sidecars.py` | verify v1 golden .bytes sidecars against the RETAIL image. |
| `audit_vtable_slot_claims.py` | REPORT-ONLY audit of vtable slot claims in include/*.h. |
| `callee_corr.py` | Compare a PS2 symbol's callee set with a PC candidate's, and RECONCILE the differences by SEARCHING OUTWARD before calling them co |
| `callers_of.py` | List every DIRECT caller of an OG address, and show which are already reconstructed. |
| `check_draft_bodies.py` | close the hole check_dup_addr.py cannot see. |
| `check_packet_append_only.py` | Guard the APPEND-ONLY rule on evidence packets, by measurement rather than good intentions. |
| `check_packet_form.py` | OBSERVABILITY-ONLY guard for packet byte-form (BOM / CR / TAB / non-ASCII). |
| `check_queue_addr_field.py` | a LIVE byte-match/implementation item WITHOUT a parseable `addr` is a DEFECT. |
| `ctor_order_screen.py` | which constructors does the t1168 member-initializer lever apply to? |
| `dat_sweep.py` | no description in the file |
| `dup_addr_decl.py` | find one OG address declared TWICE inside a single header/TU. |
| `find_boundaries.py` | Recover FUNCTION ENTRY POINTS in a PC address range from the cached whole-exe disassembly. |
| `find_pc_body.py` | Caller-side search for the PC body of an oracle symbol. |
| `floor_rescore.py` | Re-score banked REIMPLEMENTED floors against the CURRENT matcher and report what changed. |
| `gap_map.py` | Gap map: dump every rowed address in [LO, HI) |
| `gap_survey.py` | no description in the file |
| `gate_driver_2026-10-18.py` | launch the global byte-gate run, record its returncode. |
| `gate_ran.py` | Did the gate actually RUN? |
| `gate_sliceonly.py` | the COMPILE-FREE half of the byte gate, over the WHOLE tree. |
| `header_closure2.py` | Transitive .cpp closure of a header: every TU that must be re-gated after editing it. |
| `init_attribution.py` | How many of the 850 unrowed dynamic initializers can the SANDWICH actually attribute - and how often is it right when we can check |
| `init_block_owner.py` | Who owns a .data/.bss address window? |
| `init_consumer.py` | The CONSUMER signal for dynamic initializers, built once as an index and MEASURED. |
| `init_data_hi_radius.py` | Blast radius of the t1102 DATA_HI fix, plus a census of ret-only initializer bodies. |
| `init_data_order.py` | CAN A RUN'S .data DESTINATION NAME ITS COMPILAND? |
| `init_gap_tiling.py` | THE `.text` GAP AS A UNIT: do the unrowed bodies in one gap TILE one compiland? |
| `init_order_deps.py` | WHICH dynamic initializers READ a destination another initializer WRITES? |
| `init_run_rank.py` | Rank the remaining UNROWED initializer bodies by contiguous run, biggest first. |
| `init_shape_census.py` | What ARE the remaining unrowed dynamic initializers, by SHAPE? |
| `init_sinitcobject.py` | THE SELF-NAMING INITIALIZER: `sInitCObject{int, String24(""), String24(NAME)}` + `mov ecx,RECV`. |
| `keyword_mismatch.py` | Find types declared `struct` in one file and `class` in another. |
| `link_gaps.py` | bucket the whole-tree link's unresolved symbols and attach PS2-map evidence. |
| `method_alias_sweep.py` | find ONE OG function address carrying SEVERAL mangled method names. |
| `mf_intorunblend.py` | THE 1.0f/0.5f DYNAMIC INITIALIZERS ARE MF_IntoRunBlend, ONE PER COMPILAND. |
| `noname_owner.py` | Attribute a per-compiland `NoName` String24 by WHO REFERENCES IT. |
| `nosrc_triage.py` | generator for the no-src IDENTIFIED triage packet. |
| `oracle_sinit_check.py` | Cross-check LR2.MAP's `found in` column against the __sinit_ SYMBOL NAME. |
| `pc_size_audit.py` | does every row's recorded pc_size actually END where a function can end? |
| `pcsize_audit.py` | pc_size audit: find status.json entries whose recorded pc_size does not cover the whole function. |
| `pick_next_tu.py` | rank candidate byte-match TUs (unopened .objs) |
| `plan_pool_alias_batch.py` | turn docs/evidence/_audit/pool-alias-backlog.json into an exact, mechanically applicable edit plan, so a build-lock holder can clo |
| `prospect.py` | start-of-session target finder for the LR2 decomp. |
| `ps2_object_regclass.py` | IS A PS2 OBJECT A FLOAT? |
| `ps2_object_section.py` | LR2.MAP's SECTION COLUMN SAYS WHICH OF A COMPILAND'S OBJECTS IS DYNAMICALLY INITIALISED. |
| `ps2_order_audit.py` | cross-check our PC function attributions against the PS2 twin's DEFINITION ORDER. |
| `ps2_sinit_values.py` | Recover the VALUES a PS2 compiland's `__sinit_<file>.cpp` writes. |
| `ps2_twin_map.py` | PS2 twin lookup table for the LEGO Racers 2 decomp. |
| `ps2_vtables.py` | Harvest PS2 vtable blobs from SLES_504.43 + LR2.MAP and name every slot. |
| `ps2_vu_usage.py` | does a PS2 function use the VECTOR UNIT (COP2)? |
| `rdata_pool_owner.py` | ATTRIBUTE AN .obj BY THE STRING LITERALS IN ITS OWN .rdata CONSTANT POOL. |
| `register_names.py` | Attested class NAMES for every registered game-object class, straight out of the image. |
| `scan_scalar_dtors.py` | no description in the file |
| `screen_findable.py` | Which residue entries are actually FINDABLE from the caller side, right now? |
| `screen_sweep_only_floors.py` | no description in the file |
| `sinit_bridge.py` | Bridge a PS2 `__sinit_<file>` static initializer to its PC dynamic initializer, and read the constructor it calls. |
| `status_schema_audit.py` | Find status.json entries that audit_bytematch.py cannot verify, because of missing fields. |
| `survey_prose_verdicts.py` | t965 -- survey which live residue entries are ALREADY dispositioned in the ledger. |
| `tierb_prenamed.py` | Find TIER B candidates whose address is ALREADY NAMED somewhere in include/ or src/. |
| `tu_gaps.py` | per-TU completion frontier for the LR2 decomp. |
| `tu_range.py` | A translation unit's PC address range, its gaps, and whether the range is TRUSTWORTHY. |
| `v_alias.py` | no description in the file |
| `v_rank.py` | no description in the file |
| `v_split.py` | no description in the file |
| `vci_sites.py` | index every MSVC6 `vector constructor iterator` call site in .text. |
| `verify_candidate.py` | Run the whole identification battery on ONE candidate (pc_addr, oracle name) |
| `verify_proposal.py` | ISA-agnostic body-fingerprint comparison to catch mis-attributed worklist proposals. |
| `vstub_sweep.py` | Find declared-only VIRTUAL members that leave unresolved symbols, and optionally give them inline bodies. |
| `vtable_owner.py` | Which class owns the vtable at a given .rdata address? |
| `vtable_pair.py` | Pair a PS2 `__vt` against a PC vtable, slot for slot, and name what each slot resolves to. |
| `whatis.py` | one-command status.json lookup for a PC address. |
| `worklist_lockfree.py` | Generate the LOCK-FREE WORK LIST: open queue items that may run beside a lock holder. |
| `worklist_mass.py` | rank ONE size band of the byte-mass frontier into targets vs documented floors. |
