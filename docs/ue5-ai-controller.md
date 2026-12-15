# Local AI controllers (#79)

The UE controller integration uses the existing Core `Controller` / `PolicyController` interface. Core remains the simulation authority. A model receives only ObservationV1: the boolean probe is converted to FP32 in existing channel/row/column order, the vector is copied unchanged, and the first maximal Q-value selects ActionV2. Each AI slot owns its own synchronous NNERuntimeORTCpu model instance, reusable buffers and decision repeat. At repeat=6 the first decision is made at tick zero and held for six simulation steps; countdown and pause do not consume ticks. Restart creates fresh instances with the same concrete captured model IDs. There are no downloads or Python dependencies at runtime.

## Editor setup

Build the UE5.6 Development Editor target with the editor closed. Run git lfs pull to obtain all model binaries. The committed compact catalog and six model assets provide Tank vs Ranged and Ranged vs Tank v1–v3. The default computer source is Teacher to preserve existing matches.

The native fallback match setup menu includes two computer-source combo boxes. Select PvC or CvC, select the two different roles, then for each computer choose Teacher, AI (Latest), or a concrete model ID. AI (Latest) means the highest numeric compatible local release. The visible controller label shows the resolved ID. Role changes preserve an explicit version when it still matches; otherwise AI (Latest) is selected for the new ordered pair. No compatible model means Start is disabled with an error; choose Teacher explicitly to play that role pair. Human slots always use Keyboard.

Existing custom Widget Blueprints remain valid: add two UComboBoxString widgets named exactly `Player0ComputerComboBox` and `Player1ComputerComboBox`, mark them Is Variable, then compile/save the WBP. Keep existing mode, role, button and error bindings unchanged. Old layouts without the optional combos retain Teacher behavior. To test without editing the WBP, clear Arena Menu > Match Setup Menu Class on the Arena instance to use the native fallback. The starter WBP generator uses the updated layout for newly generated assets; it does not overwrite existing assets.

Blueprint callers can pass `FArenaMatchSetup` to StartConfiguredMatch with Player0Computer / Player1Computer = AI and optional Player0ModelId / Player1ModelId. Empty ID selects latest. The mode still determines human slots. GetModelId(slot) exposes the last successfully captured concrete release for future replay integration. Debug mode also accepts AI Model in Arena Map > Map Config > Player0 / Player1 > Controller Type, with Robot Type and optional Model Id.

## Local catalog and validation

See [release conventions](../Models/README.md) for the generation procedure. The catalog checks ordered pair, version, schema/fingerprint, repeat, tensor contract and local asset presence. At match start the model is loaded, tensor names/types/shapes checked, and zero-input Q-values/action compared with its export report. An invalid model rejects start; non-finite output or inference failure rejects the entire tick via Core InvalidAction, with model-specific LogRloopAI error, not a Teacher fallback. Cook settings include all model assets and stage the compact JSON; offline packaged execution still requires #80 verification.

## Development verification

In Session Frontend / Automation, run RLOOP.AI.DecisionRepeat for a counted stub-policy cadence check, and RLOOP.AI.LocalModels to exercise catalog ordering, each installed release's startup reference and valid action on an initial actual Core observation, plus mode selection and a short two-model Core match. Also manually start PvP, Human vs AI, Teacher vs AI and AI vs AI with Tank/Ranged, select v1 and v3, swap roles, pause/restart and check the LogRloopAI Ready lines. Try Scout vs Tank with AI selected; the error must be explicit. Confirm the same model ID after restart. Compare actual observations and actions against Python and measure dual-controller cost before closing #79. The test does not replace full actual-observation parity or standalone testing.
