# RLOOP — 遊戲與技術規格 v1.2

> **權威規格**：收錄已確認的機制（含 2026-12-06 補記的地圖格線與物件尺寸），取代 [v1.0](archive/RLOOP_spec_v1.0.md)（v1.0 保留於 `docs/archive/` 作歷史參考）。
> 原版中的「建議」與未核准的數值仍然是候選設計。協作流程請以 [CONTRIBUTING.md](../CONTRIBUTING.md) 為準。

雙方機器人對戰競技場｜PvP / PvC / CvC｜C++ Core + Python DQN + UE5。
架構原則：C++ Core 為唯一遊戲邏輯來源、可獨立 headless 運行；Python 經 pybind11 訓練；UE5 只接入 Core、處理輸入、推論與呈現，不重寫碰撞或戰鬥規則。

## 1. 遊戲規格

### 1.1 模式與技術分層

- **PvP**：玩家對玩家
- **PvC**：玩家對 RL agent（開發初期先以 rule-based 教官代打，agent 訓練完成後替換）
- **CvC**：RL agent 對 RL agent
- 技術分層：
  - C++ Core（原始碼位於 `Source/RLOOP_RobotArena/Core*.h` / `Core*.cpp`，CMake target `rloop_core`，不依賴 UE5）：固定步長模擬、kinematic 碰撞與推箱、戰鬥規則、observation、教官、replay 序列化
  - `bindings`（pybind11）：把環境 expose 給 Python
  - `RL/`（Python 訓練目錄，全專案唯一使用 Python 的部分）：DQN、對手池、評測
  - UE5（`Source/RLOOP_RobotArena/Arena.*`、`Robot.*` 等接入層）：渲染、玩家輸入、PvC 模型推論、replay 播放，直接呼叫 `core`
- 建議：`core` 可 headless 執行，訓練與 UE5 共用同一份規則與 observation 程式碼，避免兩套實作不一致

### 1.1.1 Issue #3–#7 可玩垂直切片契約

目前 headless Core 提供 `rloop::CoreArena::reset(seed, config)`、`step(ActionsV2)`、`state()`，由同一個 CoreArena 管理兩個 CoreRobot，以整數 tick 和固定 dt 推進。移除舊版向量式 Action 入口，離散動作為唯一公開 step 介面。離散控制器介面、`WorldStateV3`、`EventV2`、`StepResultV3` 及具體數值契約見 [Core simulation v2](core-simulation-v2.md)。`RobotStateV3` 帶有 `velocity`（cm/s），為上一 tick 的實際位移乘 tick 頻率，供 observation 作為狀態的純函式使用。

Core 使用 cm、cm/s，XY 平面原點為 (0,0)，UE5 地板為 Z=0，場地界線為 ±width/2、±height/2。已提供三種角色配置、18 actions、swept AABB 碰撞與箱組推動、同步 hitscan 戰鬥、固定精度 HP／回血與勝負判定。每個 AArena 管理一場對戰，直接持有 CoreArena、雙方持久 Controller 與固定步長計時，提供開始／重啟／暫停／繼續／停止與狀態、結果、錯誤查詢。Snapshot Presenter 由 AArena 持有，依成功 reset 後的唯讀 snapshot 生成視覺 Actor、以 render frame 單向同步機器人與可移動箱子的 XY 位置；可選擇純視覺插值。初始化後不再設定旋轉或縮放，不讀回 Transform 驗證；靜態拼接物件不更新，砲口與動畫由 Blueprint／Rig／視覺邏輯獨立控制。AArena 提供 Blueprint 唯讀機器人狀態（位置、實際速度、角色、一般 HP、冷卻秒數、存活）、模擬秒數與世代 ID，以及視覺場景建立／清除、比賽狀態改變與已提交戰鬥事件批次通知；BP_Arena 可於場景建立完成後取得兩台 Robot Visual 並自行串接對手參考。事件按提交順序通知，不得在 callback 內重入比賽生命週期操作。Debug presentation 讀取已提交的唯讀 snapshots 與逐 tick 有序事件，不驅動 Core；ARobot 提供鍵盤 action 轉換。重播由 Core ReplayV1 提供已記錄的逐 tick actions，UE5 已接入相同 AArena 播放路徑。正式地圖格線與物件 footprint 見 §1.2.1；其餘暫定幾何及數值列於 v2 契約，並非正式角色平衡。Core ReplayV1 序列化／驗證及 RL 錄製已接入，詳見 §1.13。

#### UE5 Blueprint 基礎呈現（#83）

`Content/Arena.umap` 為目前 Editor 啟動與遊戲預設關卡。專案內含 `BP_Arena`、共用 `BP_BaseRobot`、三種機器人、箱子與牆／轉角／固定掩體 Blueprint、`BP_LaserBeam`、`BP_TrackingLight` 及其模型與材質。基礎呈現採對手朝向／武器追蹤、帶阻尼的追蹤聚光燈與簡易雷射；地板與固定燈光由關卡持有，機器人、箱子與外牆／掩體由 Presenter 建立。重新開始時重新取得 Robot 參考，不由視覺層修改 Core 位置、碰撞或戰鬥判定。雷射使用 UE5 戰鬥事件的 `To`，冷卻中不播放新射擊。射程圈顯示各職業的標稱射程，圈內仍可能有固定掩體擋住攻擊。UE5 只沿著已提交的超距射線檢查固定掩體，遇到掩體時將光束截到最近交點。這項顯示修正不影響 Core 判定、傷害或 Replay 驗證。

正式遊戲預設於 BeginPlay 顯示主選單，從 Git 追蹤的 Maps/Maps.json 單一版本化目錄選擇不可變地圖 ID，使用現有能力配置；PvP 為 Keyboard/Keyboard、PvC 固定 Player0 Keyboard 與 Player1 電腦控制、CvC 為雙方電腦控制；各電腦槽獨立選擇對應職業教官或相容 AI 模型版本。正式設定禁止同職業；StartConfiguredMatch 初始化後於 Countdown 保持 tick 0 三秒，GO 的當幀不推進 Core；正式遊戲終局 R 重啟保留原配置且重新倒數。關閉 Enable Game Menus 可維持 Debug 自動開局與任意職業／控制器組合。Finished 保留終局 snapshot 並自動顯示勝負、Restart、Exit Match 結算選單；`ExitMatchToSetup` 結束一般對局後返回設定選單，結束重播後返回重播清單。

Editor 專用 Generate Menu Widget Blueprints 可於 /Game/UI/Generated/PolishV2 建立九份可編輯的選單及清單列範本與一份空白 WBP_HUD，檢查元件綁定，保留既有資產與已指定的類別。地圖、模式、雙方角色由左右按鈕切換。地圖只顯示名稱，內部使用 ID。設定無效時停用 Start，設定面板不顯示狀態或錯誤文字。重播列保留檔名、勝負與可用的縮圖。地圖列顯示名稱、寬高與縮圖，只有內建地圖附上標記。兩個清單的 Delete 和重播清單的 Watch 固定顯示，無法使用時停用。第一次按 Delete 顯示 Confirm Deletion，再按一次才刪除同一筆資料。地圖與重播共用僅顯示牆體與固定掩體的縮圖；內建及被重播引用的地圖不可刪除，+ 新增地圖進入固定正交俯視角的 3D Sandbox，以獨立 Draft 編輯並儲存新 ID。

血量及計時 HUD 由 BP_Arena 自行建立、掛載及更新，依 OnMatchStateChanged 與 Get Match State 對同一份實例設定可見性。空白 WBP_HUD 僅供選用，AArena 不會建立、掛載或移除遊戲 HUD。移除原生倒數及暫停提示，保留三秒倒數機制。

對戰設定已顯示地圖及兩方職業預覽，不生成隨機箱或決定 seed；切換職業僅重建對應機器人。只有 Sandbox 採正交相機與 UI 安全區；其他模式使用 Perspective。主選單背景固定為 Catalog 第一張內建地圖，主選單相機可指定 Level CameraActor 並由 Blueprint 動畫控制；對戰設定與固定對戰共用 Level CameraActor 基準及場地尺寸比例，Blueprint 可覆寫相機計算。PvP／PvC 暫停解鎖觀戰、繼續前恢復固定斜視角並倒數三秒（不重置 Core）；CvC／Replay 於倒數、對戰及暫停皆可自由觀戰，繼續保留相機。自由觀戰僅使用實際 Possess 的 UE 原生 DefaultPawn，離開時銷毀；GameMode 預設為不移動且無可見 Mesh 的 APawn。P 暫停／繼續，獨立底部 WBP_PauseMenu 提供 Continue／Quit。AI 模型整合見 §1.13。

本版保留雷射、追蹤燈與射程圈，省略額外戰鬥特效及音效（#34）。地圖與機器人直接顯示，開局時依初始狀態放置隨機箱並開始倒數，省略掉落動畫（#70）。實際 Blueprint 接線、素材授權及 UE5.6 PIE 驗證以 PR 檢查紀錄為準。

### 1.2 競技場

- 有界 2D 平面，邊界為牆
- 固定掩體（不可移動）與可移動掩體（只能平移、不可旋轉）各數個
- 場景由獨立 MapConfig 描述（尺寸、掩體數量與位置、雙方職業及出生點）；UE 使用 FArenaMapConfig，直接在 BP_Arena 的 Details Panel 編輯地圖及角色能力設定。curriculum 只需調整 config
- 每場初始化保留原有掩體，另外生成 MapConfig 指定數量的 80 × 80 cm 可移動箱子（`randomBoxCount` 預設 3，0 為停用）。生成位置由 seed 決定，不得超出場地或與機器人、其他掩體重疊。總掩體數最多 256，無法放置全部箱子時 reset 回報錯誤。UE 每次開始／重啟使用新 seed；訓練端可指定 seed 重現場景。
- 建議：訓練時雙方鏡像出生並加小幅隨機擾動；PvP 測試使用固定出生點

#### 1.2.1 地圖格線與固定尺寸（已確認）

- 正式地圖採用 100 × 100 cm 的建構格線（Map Grid），場地長、寬為 100 cm 的正整數倍。格線以場地左下角 `(-width/2, -height/2)` 為起點，沿世界 X、Y 軸排列。
- 固定掩體由一格或多格相鄰格子構成，矩形掩體的四邊皆須對齊 Map Grid。例如 100 × 200 cm 的固定掩體可由兩個 100 × 100 cm 視覺模組拼接；Core 仍可用單一矩形 AABB 表示該掩體。視覺模組不另行決定碰撞。
- 可移動掩體（箱子）的固定碰撞 footprint 為 80 × 80 cm（各軸 half-extent = 40 cm），只平移、不旋轉，位置不受 Map Grid 限制。
- Tank、Scout、Ranged 的固定碰撞 footprint 皆為 50 × 50 cm（各軸 half-extent = 25 cm），位置不受 Map Grid 限制。外觀可以不同，視覺旋轉不改變 Core AABB。
- Map Grid 只限制正式地圖的建構，不量化局內位置、移動、碰撞或攻擊；與 Observation v1 的 50 cm probe 格距無關。
- 正式 Catalog 地圖限制寬 900–1500 cm、長 700–1300 cm（100 cm 格線）；Core / inline Debug 不受此上限限制。Sandbox 以固定正交相機依最大場地及 viewport 安全區構圖（右側工具列 25%），不因地圖尺寸改變而移動；滑鼠矩形框選建立單一固定障礙物，移動箱及出生點置於格子中心，尺寸改變需確認清空已編輯的障礙物與出生點。只編輯 Draft，不生成隨機箱，不建立正式對戰；Save 驗證後寫入新 ID。外牆採 100 × 100 cm 視覺模組，位於可遊玩範圍外側（內側貼齊 Core 邊界），四角以獨立轉角模組銜接。地板由美術直接放置於 Level，頂面 Z=0，覆蓋正式最大場地 1500 × 1300 cm（含外牆為 1700 × 1500 cm）；Presenter 不生成、驗證或清除地板。固定掩體、箱子、機器人及場地模組使用固定參考 footprint，不以 runtime scaling 配合非正式尺寸；UE 視覺介面回報不相容尺寸／格線。美術由共用 C++ Visual Actor／Robot 基底自行建立各資產的 Blueprint Child，於 Class Defaults 設定參考 footprint 與牆面旋轉選項，在 VisualRoot 下校準 mesh 的局部位置、旋轉、比例、高度及新增純視覺邏輯；不為各資產子型別建立 C++ 類別。直牆、轉角與固定掩體由各 Blueprint 校準一個 Static Mesh Component，再由 ISM 於共用 Actor 內拼接（直牆／轉角各一 Actor、每個固定掩體 ID 一 Actor）；箱子與雙方機器人各有獨立 Actor。視覺層不修改 Core 設定或碰撞，尺寸或素材不相容時回報獨立視覺初始化錯誤，不影響對戰；Debug Overlay 僅由 Draw Debug Arena 開關控制。

### 1.3 機器人

**屬性（依類型定義於獨立 config，UE Editor 可調整）**

純 C++ 預設值在 CoreRobotConfig.h；目前三種角色的完整數值見 [Core simulation v2 — Configuration](core-simulation-v2.md#configuration)。這些是可調整的 Core 預設值，並非已定案的正式角色平衡。UE 的 FRobotAbilitySet 提供三種角色 EditAnywhere 屬性。地圖只選擇角色，不複製能力數值。

- 最大生命值
- 單下攻擊傷害
- 攻擊冷卻
- 攻擊距離
- 移動速度
- 脫戰回血量
- 碰撞尺寸：三種角色皆為 50 × 50 cm 的方形 AABB（見 §1.2.1）；脫戰等待時間、推動減速係數為全域參數。

**戰鬥狀態（執行期）**

- 當前生命值
- 當前攻擊冷卻
- 內部另需「脫戰計時」

**角色定義**（「—」表示原始需求未指定；實際數值寫在 `robot_types` config，之後依對戰結果平衡）

| 角色 | 生命 | 單下傷害 | 冷卻 | DPS | 射程 | 移速 | 脫戰回血 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| tank | 高 | — | — | 高 | 中 | — | — |
| scout | — | 高 | 長 | 低 | 低 | 高 | 高 |
| ranged | 低 | — | — | 中 | 高 | — | — |

- tank：持續交戰幾乎無敵，鼓勵貼臉、積極進攻；需靠地形與走位逼對方進入近距離交戰
- scout：靠頻繁進場換血 → 脫戰回血取勝
- ranged：靠維持距離耗死對方

**Agent 組合**

- 相同角色不對戰，共 3 種對戰組合；每個組合雙方各訓練一個 agent，共 6 個模型，以（自己角色, 對手角色）命名：
  - `tank_vs_scout`、`scout_vs_tank`
  - `tank_vs_ranged`、`ranged_vs_tank`
  - `scout_vs_ranged`、`ranged_vs_scout`

### 1.4 動作空間（18）

- 移動 9 種：不動 + 八方位（N、NE、E、SE、S、SW、W、NW）
- 攻擊 2 種：否 / 是
- 已採用建議編碼：`action = move_id * 2 + attack`；`ActionV2` 的 move_id 依序為不動、N、NE、E、SE、S、SW、W、NW（Core 的 N 為 +Y）
- 移動與攻擊可同時進行，攻擊後無僵直
- 斜向移動需正規化，確保各方向速度一致
- 冷卻中或超距時仍可發出攻擊指令，只是無效（不做 action masking，由 agent 自己學）

### 1.5 攻擊與傷害（已確認）

- 雷射自動瞄準、hitscan、無飛行時間。
- 每 tick 同時取得雙方 action，**先處理位移與碰撞**，再從位移後的相同世界狀態判定雙方攻擊，**最後同時結算傷害及死亡**。雙方不能因 player ID 先後處理而獲得優勢。
- 冷卻中按攻擊：`on_cooldown`，沒有發射、不消耗新冷卻、不重置脫戰計時。
- 冷卻已完成時發出攻擊指令：**視為成功發射，立即消耗冷卻並重置脫戰計時**，無論最後有無造成傷害。超出射程也算發射。
- 發射後依序判定：
  1. 對手不在射程內：`out_of_range`、傷害 0；仍可向對手方向呈現雷射效果。
  2. 連線穿過任一固定掩體：`blocked`、傷害 0、雷射被截斷。
  3. 連線穿過 n 個不同可移動掩體：`reduced`，傷害 = 原傷害 × `0.25^n`。
  4. 未受掩體影響：`hit`、完整傷害。
- 固定掩體永遠優先。兩層可移動掩體的倍率是 `0.0625`，不是 `0.625`。
- Core 回傳 `result_code`、`actual_damage`、可供 renderer 使用的射線事件；攻擊幾何邊界定義需有獨立測試。
- **僅 UE5 呈現層**　對於 Core 已判定為 `out_of_range` 的射擊，UE5 只在該 tick 的 `From` 到 `To`（最大射程端點）這段閉線段上檢查固定掩體。若接觸固定掩體，Blueprint 戰鬥事件與 Debug 射線顯示 `Blocked`，`To` 截至最近的接觸點。剛好碰到射程端點也算遮擋。若固定掩體在射程外或僅穿過可移動箱子，保留 `OutOfRange` 與原始端點。座標為世界平面公分（Z=0）。此調整不影響 Core 原始事件、傷害、冷卻、回血、RL 統計、獎勵及 Replay 驗證。

### 1.6 Kinematic 移動、碰撞與連鎖推箱（已確認）

**不需要真實動力學模擬，也不強制使用 Box2D。** 需求中的「箱子質量 0、完全無彈性、轉動慣量無限大」應視為遊戲行為：箱子只能平移、不能旋轉或反彈、不保留慣性；沒有推動時立即停止。

- 機器人接觸箱子**且朝箱子方向移動**時才觸發推動；只接觸不推不減速。
- 推動中機器人移速乘 `push_speed_multiplier`（預設 `0.5`，configurable）；**不論同時推多少箱子，只減速一次**。
- 箱子允許連鎖推動，但接觸不代表綁定：只在相對接近的接觸法向傳遞推動分量；切向擦過及分離方向不傳遞推力。直接受推箱保留推動者向量；每個推動者的每個分量在同一箱子最多計一次，即使存在多條傳遞路徑。每次接觸事件重新計算，無永久群組。
- 同時推動時計算各推動者**減速後的推動速度向量**之和 `s = Σv_i`。各箱子收到的有效速度向量按**整體向量長度** clamp：若 `|s| > v_max`，則 `v_box = s × (v_max / |s|)`；否則 `v_box = s`。若 `s = 0` 則靜止。不得逐軸 clamp，亦不得因多個推動者提高 `v_max`。
- 已確認範例：`(3,4) + (4,3) = (7,7)`，當原本速度長度上限為 5，最終為 `(5/√2, 5/√2)`。
- `v_max` 是原本的箱子速度長度限制，須由 config／明確契約定義；目前**不替角色與場景填入未確認的數值**。
- 方向相反的推動向量按相加抵消；結果不得取決於玩家／箱子的遍歷順序。
- 牆壁、固定掩體及箱子不可互相穿透；箱子撞到障礙時限制合法位移，阻擋只透過壓縮接觸限制後方箱子。角落、箱組碰撞與雙人對推列入 regression tests。
- 八方向斜向移動須正規化。固定模擬時間步長 `dt`，不使用加速度或動量來模擬推動。

**滑動規則**：機器人直接接觸場地外牆或場內固定掩體並朝牆斜向移動時，先移除所有被靜態牆面阻擋的輸入方向，將剩餘切向輸入恢復至原始移速，再進行推箱判定與減速及相對碰撞限制；因此貼右側牆面按 W+D 等同按 W。若在 tick 中途撞到牆面，只在接觸後剩餘時間套用新速度；離開固定掩體接觸面後恢復原本輸入。角落兩個方向皆受阻時停止。箱子與場地外牆或固定掩體的接觸仍只移除朝障礙物內部的速度分量，保留原有切向速度，不重新正規化。靜態碰撞限制各箱子的法向分量，再透過相對速度限制阻止其他箱子穿透；切向移動不會拖動鄰箱。機器人跟隨箱子時只限制會穿透箱子的分量；不得在推箱減速或碰撞限制後恢復速度。

**機器人互撞滑動**：雙方以相同規則限制相對接近的法向速度，保留切向與分離方向。相向法向分量停止；同向時僅較快的後方機器人受到前方速度限制，不會被動推動另一方。離開接觸面時重新計算速度，不依玩家 ID 決定優先權。

**暫定實作（待團隊驗證，不視為最終核准）**：機器人以正方形 AABB 表示，接觸容差 1e-7 cm，箱子速限獨立配置。詳細 swept contact 契約見 [Core simulation v2](core-simulation-v2.md)。

### 1.7 脫戰回血（已確認）

- 持續 `out_of_combat_delay` 秒沒有受傷、沒有**成功發射**攻擊，開始以角色設定的 **HP/s** 回血，最高不超過最大 HP。
- 受到傷害，或成功發射（包含超距、被擋、減傷或命中），重置計時並停止回血。
- 冷卻中按攻擊但沒有發射：**不重置**計時。
- 等待秒數、回血率放 config，與固定 dt 無關。

### 1.8 勝負與超時（已確認）

- HP ≤ 0 即落敗；**同 tick 雙方都死亡才算同歸於盡的平手**。
- 時間到時比較**剩餘 HP 百分比**，較高者獲勝。**百分比完全相等才平手**，無任何勝率／HP 差異容忍範圍。
- 不同最大 HP 可透過 `HP_A × MaxHP_B` 和 `HP_B × MaxHP_A` 比較。實作需明訂固定精度／rounding 方式，避免浮點誤差造成假平手。
- 回合時限、角色 HP 具體數值仍由 config 定義，現階段不平衡調參。

### 1.9 RL 觀測空間（候選，待訓練驗證）

實作中的 Observation v1 以 [observation-v1.md](observation-v1.md) 為準；以下為設計背景，兩者不一致時以該文件為準。

- 場地：兩張以自己為中心的 25×25 probe（二值）——可移動掩體圖、固定掩體圖
- 對手相對座標（dx, dy）與距離
- 對手各項數值現值（以當前生命、當前冷卻為主；靜態屬性因對手角色固定，等同常數）
- 視線資訊：`los_multiplier`，固定掩體擋住為 0，否則為 0.25ⁿ（n 為連線穿過的可移動掩體數），與戰鬥共用同一個視線函式
- 自己的戰鬥狀態：當前生命、當前攻擊冷卻
- 建議：數值正規化到 \[0,1\] 或 \[-1,1\]；probe 格距固定為 50 cm（屬於 Observation v1 schema，變更需升版）；場外格子視為固定掩體
- 建議網路：probe 走 CNN 分支、其餘向量走 MLP 分支，再合併
- 攻擊結果碼與傷害值放在 `info`，不進 observation，供 reward 使用
- Observation schema 從首版就版本化；評估加入自己／對手速度（State 已提供 `velocity`）、frame stack，不將所有動態資訊一律推遲到後期。

### 1.10 Reward（v0 候選、非已確認）

實作於 Python `RL/rloop_rl/reward.py`（Core 不含 reward），細節見 [RL/README.md](../RL/README.md#reward-v0)。

- 終局：勝 +1 / 敗 −1 / 平 0（`w_term`，預設 1.0）
- HP 比例差：每步 `w_hp × [Δ(自己 HP / 自己最大 HP) − Δ(對手 HP / 對手最大 HP)]`（預設 `w_hp` 0.5）。造成傷害與自己回血為正，受到傷害與對手回血為負。整局加總等於終局 HP 比例差，與勝負同號
- 攻擊失敗（`out_of_range`、`blocked`）懲罰與每步時間懲罰：保留開關，預設 0（超距／被擋發射本身已消耗冷卻並重置脫戰計時；放風箏、領先後拖時間是合法勝法）
- 不加角色專屬 shaping
- 權重放 config，依訓練結果調整；模型須記錄所用權重

### 1.11 訓練流程

1. 先做 PvC，並實作 rule-based 教官，確認教官具備基本對戰能力。目前 Tank 教官採用 Headless Core 的 Controller 介面；以八方向 A* 尋找無遮擋且距離不超過射程減 50 cm 的攻擊位置，箱子減傷時仍持續請求攻擊。Scout 教官共用 Tank 的接近導航，只在目前及所有對手合法下一步移動的 Core 預測結果皆為無遮擋 Hit 時發出攻擊；射擊後在冷卻期間撤退、不開火；以對手射程 + 50 cm 為初始避險門檻，未受固定掩體保護且未達門檻時優先尋找固定掩體或安全距離；已受固定掩體保護或達門檻後，持續尋找距離對手最遠的可達安全位置，不再因達到安全距離而停止；若無更遠可達位置才停下，並每 tick 重新規劃。冷卻結束且 HP 百分比嚴格領先，或雙方均滿血時重新接近；其餘情況繼續躲避回血。Ranged 教官優先檢查敵我距離是否嚴格小於對手攻擊射程：若是，共用撤退導航的原始安全距離模式（不啟用 Scout 的最遠距離模式），以對手射程 + 50 cm 為規劃安全距離，不為保持攻擊路徑或自身射程而改變逃跑方向；每 tick 重新判定，離開危險範圍後恢復一般策略。非緊急狀態下，在距離大於等於自身射程時共用 Tank 的追擊導航；在射程內撤退，目的地優先順序為無遮擋命中 > 箱子減傷命中 > 無法攻擊，同級盡量拉開距離但不主動超出自身射程；必要時可繞路或暫時縮短距離以取得較高攻擊品質。若無更佳可達位置，維持目前位置。無遮擋或箱子減傷時均請求攻擊，包含冷卻期間與緊急撤退（攻擊不影響逃跑方向）。UE 地圖設定可為雙方獨立選擇 Keyboard、Tank Teacher、Scout Teacher 、Ranged Teacher（教官固定對應職業）或 AI Model（依 Robot Type 及對手配對選模型）。這些策略為暫定基準。訓練時可透過 `VecArena` 的原生控制槽讓教官控制任一側（每 tick 決策，見 [RL/README.md](../RL/README.md#native-teachers)）；Tank 與 Ranged 教官已在該路徑上測試，Scout 教官已接上但尚未測試。
2. 以教官為對手，訓練每個組合的 v1 agent（共 6 個）
3. CvC：同組合的兩個 agent 互打
4. 以對手池（教官 + 歷史版本）對戰，避免遺忘已學會的策略。自動聯賽 `RL/tools/league.py`：兩個角色輪流訓練數代，每代從同角色上一代的權重微調（`--init-from`、鏡像增強；也可指定某角色從頭訓練：`--start ROLE=scratch` 以該角色教官為第 0 代，其第一代從隨機網路開始，步數與訓練選項可另設；也可為單一角色的每一代附加訓練選項：`--role-train-args`），對手池候選為交叉對戰矩陣中另一角色的所有參賽者（已登記模型、歷代、教官、Random）加上站樁，依 PFSP 決定比例（對每個對手的得分率 p 給權重 (1 − p)²，另有最低比例：另一角色最新一代 0.3、其他歷史 agent 合計 0.15（平均分配，避免遺忘：權重依起點的得分率計算，起點已勝過的對手否則幾乎分不到比例）、教官 0.1、Random 與站樁各 0.05）；`best.pt` 依加權得分率挑選，最新對手與池中歷史 agent 各佔一半權重；每代前後更新交叉對戰矩陣與評分，並對最新對手做軌跡分析。細節見 [RL/README.md](../RL/README.md#league)。
5. Curriculum learning：逐步增加戰場複雜度
6. 若難以訓練，再於 observation 加入高階戰場指標

- 演算法：手寫 PyTorch DQN（`RL/rloop_rl/dqn/`、`RL/tools/train_dqn.py`，細節見 [RL/README.md](../RL/README.md#dqn-training)）。Double DQN 與 n-step（n = 3）預設開啟，各為一個開關；Dueling 預設關閉；不實作 PER；ONNX 匯出由獨立工具 `RL/tools/export_onnx.py` 負責（見 §1.13）。
  - 網路：probe CNN（Conv 32 → Conv 64 stride 2 → Conv 64 stride 2 → 256）＋ vec MLP（128 → 128），串接後 → 256 → 18 個 Q 值。
  - 超參數：γ 0.99、Adam lr 1e-4、Huber loss、梯度範數上限 10、batch 256、replay buffer 50 萬筆（probe 以 packbits 壓縮）、儲存 5 萬筆後開始學習、每 2,000 次梯度更新硬同步 target 網路。64 個 env，每次 env step 更新 1 次；ε 在前 100 萬個 learner 決策步由 1.0 線性降到 0.05。
  - 超時為真正終局，不 bootstrap；n-step 回報在 done 處截斷，不跨越 auto-reset。Observation v1 已含雙方速度，不疊多幀。
  - 鏡像資料增強（`--mirror`，預設關閉）：預設地圖左右對稱，而 Observation v1 使用世界座標，左右兩側出生的同一局面對網路是不同的輸入。開啟後每筆 transition 另以 x = 0 為軸鏡像（probe 欄位左右反轉、`self_vx`／`opp_vx`／`rel_x` 取負、東西向移動互換）存入獨立的 buffer 串流；推論與評測不變。
  - 對手池：按 env slot 分配而非按局數抽，權重即收集到的 transition 比例；以最大餘數法換算 env 數並交錯排列，讓教官 env 平均分散到各執行緒；換階段時每個 env 在下一次 reset 才生效。`ranged_vs_tank` 預設：第 1 階段（第 0 步起）Tank 教官、Random、站樁各三分之一；第 2 階段（第 1,000,000 步起）50%／25%／25%。ChaseFire 尋路不對稱（在某一側卡住的比例遠高於另一側），不再用於訓練或評測；#61 之前的預設含 ChaseFire（`ranged_vs_tank_v1` 即以舊預設訓練）。池中也可放入凍結的已訓練 agent（`dqn:<checkpoint>` 或已登記的 `model:<name>`，見 §1.12），在訓練裝置上推論；其來源（spec、sha256、matchup、訓練步數、git commit）記錄於 `config.json` 與 checkpoint metadata。若該 agent 訓練時的 arena 設定與本次不同、未記錄 arena，或訓練角色與所扮演角色不同，只印警告、不拒絕。池中每個對手可個別覆寫其角色的攻擊傷害與冷卻（`--opponent-stats NAME:attack_damage=…,cooldown_ms=…`，例如冷卻較長的 Tank 教官作為 curriculum 對手），只作用於該對手的 env 與評測對局，記錄於 `config.json` 與 checkpoint metadata。`guard` 對手站定不動，只在對手位於自身射程內且有視線時開火；不會射空，因此脫戰後會回血（`constant:1` 每 tick 開火、永不回血）。
  - 初始權重（`--init-from`，預設關閉）：可從既有 checkpoint（`dqn:<checkpoint>` 或 `model:<name>`）的權重開始訓練，而非隨機網路。observation、action、`repeat` 或網路結構不符即拒絕；角色或 arena 不符只印警告。只載入權重：target 網路複製自載入的權重，optimizer、replay buffer 與 ε 排程都重新開始。開始訓練前先評測一次（第 0 步），結果也參加 `best.pt` 挑選；來源記錄於 `config.json` 與 checkpoint metadata 的 `init_from`。
  - 訓練出生點（`--spawn`，預設 `fixed`）：`fixed` 為預設地圖的鏡像出生點加 ±30 cm 擾動；`random` 在場內均勻隨機放置雙方，避開地圖上配置的障礙物，且相距至少 `--spawn-min-distance`（預設 300 cm）；`mixed` 每局以 `--spawn-random-prob`（預設 0.5）的機率使用 `random`，否則使用 `fixed`。評測一律使用 `fixed`。
  - 評測：每 10 萬個決策步以貪婪策略（ε = 0）透過 match runner 對 Tank 教官打 50 seeds × 兩側＋2 場標準局（seed 0 的精確出生點，含 seed 0 的隨機箱子），對其他池內對手各打 20 seeds × 兩側；`best.pt` 依對教官勝率、再依 `phi_end` 平均挑選；指定 `--eval-select` 時改依所列對手的加權得分率（勝 + 和局算半勝）挑選。
  - Checkpoint metadata：observation schema 版本與 fingerprint、action schema 版本、`repeat`、matchup、reward 權重、γ、n、網路結構、已訓練決策步數、git commit、初始權重來源（`init_from`，有用 `--init-from` 時），以及訓練用的 arena 設定（角色數值、地圖、隨機箱子數，只記錄不檢查）；載入時 observation、action、`repeat` 或網路結構不符即拒絕。

### 1.12 Agent 對戰比較（基礎版需於 DQN 前可用）

基礎 Match runner 實作於 `RL/rloop_rl/match_runner.py` 與 `RL/tools/match.py`，細節見 [RL/README.md](../RL/README.md#match-runner)。目前提供勝／敗／平與 95% 區間、依出生側拆分的戰績、KO／超時、存活 tick、剩餘 HP%、`phi_end`、傷害、回血、命中率與空擊率，以及箱子減傷命中次數（`Reduced`）。掩體吸收的傷害量尚未實作。評測沿用訓練的鏡像出生點擾動（±30 cm），以固定 seeds 每個 seed 交換出生側各打一場。seed 也決定 Core 的隨機箱子配置（`randomBoxCount`），所以每個 seed 的出生點擾動與箱子位置都不同，同一 seed 的兩場配置相同。seed 0 的兩場精確出生點對戰（含 seed 0 的隨機箱子）另列為標準局。

對局軌跡分析：`run_matches` 可記錄每場的動作，`RL/rloop_rl/trace.py` 用單一 `rn.Arena` 逐 tick 重播並與紀錄比對，產生雙方位置、HP、視線、箱子位置與攻擊事件的 trace（分析用格式 `rloop_trace` v1，不是 §1.13 的 Replay）；`RL/tools/trace_match.py` 畫出每場的地圖路徑與時間序列，`RL/tools/analyze_matches.py` 依出生側與結果彙整卡住比例、視線比例、射程內且有視線的比例、射擊結果與位置熱度圖。細節見 [RL/README.md](../RL/README.md#match-traces)。

- Match runner：輸入（A, B, 場景, 場數, seeds），輸出對戰統計
- 指標：勝率、平均存活時間、剩餘生命、傷害輸出、命中率與空擊率、掩體吸收傷害
- 交叉對戰矩陣（round-robin）與評分：`RL/tools/cross_play.py` 讓第一個角色（預設 Tank）的每個參賽者與第二個角色（Ranged）的每個參賽者，在同一組 held-out seeds 上兩側各打一場。參賽者為已登記的模型、該角色的教官與 `random:1`。兩側行為差異極大的參賽者預設排除，原因列在輸出中：`tank_vs_ranged_v1`（加入鏡像增強前訓練，已由 `tank_vs_ranged_v2` 取代），以及 ChaseFire（尋路不對稱，在某一側卡住的比例遠高於另一側；也不再作為訓練對手）。每組結果依雙方身分、seeds、設定與決定對局的程式版本快取。評分採 Bradley–Terry（和局算半勝、弱先驗、Elo 刻度、以 seed 重抽估 95% 區間），只在同角色之間比較。細節見 [RL/README.md](../RL/README.md#cross-play-matrix-and-ratings)。
- Model registry：版本、訓練設定、observation 版本。基礎版已實作：發布的模型存於私有 Hugging Face model repo，`RL/models.json` 以名稱 `<learner>_vs_<opponent>_v<N>` 記錄 repo commit 與 sha256，`model:<name>` 下載後驗證再載入，`RL/tools/upload_model.py` 負責上傳與登記；checkpoint metadata 帶 observation／action 版本與訓練設定。細節見 [RL/README.md](../RL/README.md#sharing-models)。
- 基礎 Match runner 應在第一組 DQN 訓練前可用；以固定 seed、交換出生側比較，並區分角色本身的平衡與 agent 學習能力。

### 1.13 Replay 與模型交付

- ReplayV1（#75 Core 資料結構、digest、JSONL codec 與 headless recorder/verifier 已實作；RL 錄製與共用檔案發布已接入；UE5 已接入本地 Replay Repository、錄製、播放與原生選單，依單一 JSON Map Repository 的 ID/hash 解析地圖並保護被引用地圖）：UE5 對戰、RL 訓練及評測共用一套可攜式 C++ Core 格式與驗證契約，不依賴 UE5、Python、原始 Teacher 或 AI 模型。
  - 檔案採 UTF-8 JSON Lines（JSONL），每場一個 `.rloopreplay` 檔。第一行為完整 metadata header（含終局結果，支援不讀取全部 tick 的列表掃描），後續每行為一個成功提交的 Core tick。Header 包含 Replay/schema/Core 相容版本、Map ID 與不可變 Map 內容 hash、完整 resolved config 及其 hash、seed、雙方角色與原始 Controller metadata（AI 使用實際解析的模型 ID）、tick 數、結果及雙方 final/max HP。uint64 seed 以十進位字串無損儲存。
  - 地圖採外部 Reference，不內嵌 Map Definition。UE5 使用 Git 追蹤的 Maps/Maps.json（schemaVersion 1），以 builtIn 區分內建／自建；不儲存 Controller 或實際職業，沿用 ReplayV1 原始地圖 hash 的固定基準職業。已儲存地圖不可原地修改，新增採新 ID；無法確認重播參照時禁止刪除。以 Map ID + 內容 hash 驗證原始地圖定義（尺寸、已配置障礙物、預設出生點及其他地圖欄位）；不以目前同名地圖或最新版本替代。原始地圖與 seed 仍為地圖重建的基礎；Core 的 seed 生成隨機箱子配置時必須使用當場 resolved config，包含實際出生位置與角色尺寸等條件。
  - 每場 Replay 必須保存實際傳入 `CoreArena::reset(seed, config)` 的完整非地圖模擬設定，以及相對於 Map Definition 的所有有效對局設定（例如實際角色、出生位置、隨機箱子數量、角色數值、tick rate、對局時限及其他規則參數）。播放先驗證外部 Map，再套用當場設定重建完整 `ArenaConfig`，驗證 resolved config hash，使用原 seed reset 並驗證 tick-zero 狀態。RL `ScenarioSampler` 的 learner side、spawn jitter、random/mixed spawn 等以已解析結果記錄，不依賴 NumPy RNG 或重跑 sampler；修改地圖尺寸、已配置障礙物等 Map Definition 內容時，必須提供對應不可變 Map Reference，而非默默覆寫原 Map。Map hash 驗證原始地圖，config hash 驗證實際對局配置，兩者不可互相替代。
  - 每 tick 記錄 Player0、Player1 順序的實際提交 ActionV2（0–17）、有序 EventV2 與狀態驗證摘要；tick 0 為 reset 後狀態，無 action。RL action repeat 必須展開成每個成功提交 tick，原生 Teacher 必須記錄實際 action（不可用 -1 代替）。Countdown、pause、未提交 step 不計入；播放不得重新推論或決策。相同 seed/config/actions 在文件指定平台及數值契約下應可逐 tick 重現；不承諾跨平台浮點 bitwise equality。版本、地圖、config、tick/event/state 或終局驗證不符時明確拒絕或停止，不得靜默降級。
  - UE5 與 RL 共用上述 codec/recorder；RL 支援抽樣及完整對局錄製，訓練預設關閉，僅完成正常終局的對局才發布檔案。既有 `rloop_trace`（分析）及 DQN ReplayBuffer（學習資料）不是 ReplayV1。UE5 本地 Replay Repository 使用可寫入的 `Saved/Replays/`，進入 library 時掃描 header，選擇 Watch 才讀取完整 tick stream；共用存檔先完成暫存檔，再以不覆寫的原子發布（same-volume hard link）；不支援者回報錯誤，不降級成覆寫。
  - Replay Library 採統一列表，預設顯示所有 Replay；不依一般遊戲、RL 訓練或評測來源分類或篩選，也不標示標準／修改過的對局設定。所有來源使用相同檔案格式、載入驗證、播放流程及條目呈現；清單列顯示不含副檔名的檔名、勝負及可用的地圖縮圖。原始 Controller、對局長度所需的 tick 數與頻率、終局血量保留在檔頭，清單不另列這些欄位。完整 resolved config 仍必須保存並驗證，UI 不顯示差異不代表省略設定或放寬相容性檢查。原始 Controller 身分如有正式模型 ID 則保存該 ID；尚未發布的訓練策略可保存其實際身分 metadata，不要求存在正式模型檔案，且此 metadata 不參與重演決策。
  - Replay 檔名為統一的人類可讀名稱，由 UE5 與 RL 共用命名規則：一般遊戲為 `A vs B #N.rloopreplay`，訓練為 `(RL Training) A vs B #N.rloopreplay`，評測為 `(RL Evaluation) A vs B #N.rloopreplay`。A、B 使用當場 Player0、Player1 的角色顯示名稱（Tank、Scout、Ranged），保持原始 slot 順序，不依勝負、learner side 或模型 ID 重排；N 為從 1 開始的正整數。來源僅透過檔名標註，library 顯示檔名去除副檔名作為條目名稱，不設來源分類、篩選或設定差異標示，亦不以檔名判斷重演相容性。
  - 編號以輸出目錄、來源前綴及有序角色配對為獨立序列，掃描現有同系列檔名，取最大有效編號 + 1（無現有檔案時為 1），不回填中間缺號；若刪除最後一筆，該編號可再次使用。比較檔名時須考慮 Windows 大小寫不敏感；多個 RL workers 或 UE5 同時寫入時，發布必須使用不覆寫既有檔案的原子操作，碰撞則重新選號並重試，不得僅依掃描結果或直接覆蓋。手動更名或匯入的檔案仍依內容驗證，不因不符合命名慣例而拒絕播放；符合命名慣例者參與編號掃描。檔名並非 replay 內容或身份的權威來源。
  - 相容性維護：新增任何影響 reset、模擬、RNG、action/event/state 或終局的訓練／遊戲設計時，必須在同一變更同步審查完整 resolved config 序列化、hash 正規化、map/config 欄位邊界、版本與相容性檢查、跨 UE5/RL round-trip regression 及相關文件。新增純訓練 metadata 不得改變播放語義；影響模擬的未知欄位或不相容版本不得靜默忽略。Canonical hash 採固定欄位順序、big-endian 二進位數值與 SHA-256，狀態及事件驗證採精確值（非 epsilon）；詳見 [ReplayV1 digest 規格](replay-v1.md)。JSONL 欄位型別、大小限制與 Core 錄製／重演驗證 API 同見 [ReplayV1 規格](replay-v1.md)。
- 離線模型匯出工具 `RL/tools/export_onnx.py` 將已登記的本機 checkpoint 轉成固定 FP32 ONNX 並產生驗證 JSON；正式發布位置為 `Models/<matchup>/<model_id>.onnx` 與同名 JSON，ONNX 使用 Git LFS。#79 正式 Controller 改採 Win64 Native ONNX Runtime 1.22.0 CPU，同步直接讀取本機 ONNX 檔與 JSON，無須 UE 匯入 UAsset、模型 Cook 或固定 catalog；遊戲每次開啟設定頁重新掃描。新相容模型可直接放進打包遊戲專案的 Models 目錄。透過既有 PolicyController 接收 Core Observation，空 ID 代表最高相容版本；每槽獨立 session，依 metadata repeat 保持 Action，Restart 固定已解析的模型 ID。PvC／CvC 電腦槽可選 Teacher、AI (Latest) 或指定模型 ID，Human 槽維持 Keyboard。#67 NNE 實測僅屬歷史可行性證據，Native ORT 需重新實測，Standalone 離線與授權驗證歸 #80。詳見 [AI Controller](ue5-ai-controller.md) 與 [模型發布規範](../Models/README.md)。
- Observation 由同一份 C++ Core 產生；`ActionV2`、`ObservationV1`、`ReplayV1` 和 model metadata 均須版本化，模型載入時檢查相容性。

## 2. 已確認的共識與尚未定案事項

| 決策 | 結果 |
| --- | --- |
| Git workflow | 單一 `main` + feature branches + PR；merge commit 保留完整 commit 歷史；Conventional Commits；Issue 以 Type/Area/Priority 分類（內文標註即可，labels 可選）；文件隨 PR 同步更新 |
| 開發策略 | 垂直切片、Issues 分批建立 |
| G1 | 位移後同時判定攻擊，並同時結算雙方傷害 |
| G2 | 成功發射即消耗冷卻並重置脫戰計時；冷卻中的按鍵無效 |
| G3 | 超時以剩餘 HP 百分比判勝，完全相等才平手；同 tick 雙亡平手 |
| G4 | 無動量／反彈／旋轉的 kinematic 箱子、推動時機器人速度乘 0.5（可設定）、不疊加 |
| G4-A | 可連鎖推；多個機器人速度向量相加，再對原速度長度上限 clamp |
| 角色平衡 | 以跨地圖與交換出生側後的 matchup 勝率接近 50:50 為目標；個別地圖可不同 |

**保留待定、暫不討論數值**：角色 HP／傷害／冷卻／射程／移速／回血，地圖大小與掩體佈局，回合時長，脫戰等待時間，箱子速度上限的具體值，其他碰撞邊界與動態物體接觸細節，Observation probe/速度特徵，reward 權重，正式模型資產登記細節與跨平台打包相容性。原 spec 標記「建議」的預設仍只是候選，不是已核准機制。

## 3. 里程碑與垂直切片 Roadmap

| Phase | 交付成果 |
| --- | --- |
| P0 | 文件規範、CMake、CI、測試骨架 |
| P1 | Headless Core、固定 dt、可重現的空場對局 |
| P2 | Kinematic 箱子／連鎖推動、攻擊與回血、PvP debug viewer |
| P3 | 版本化 Observation、pybind11、基本 Match runner |
| P4 | Rule-based teacher 與**一組角色對戰** DQN prototype、固定基準測試 |
| P5 | 擴展到六個 agents、CvC、model registry、對手池與 curriculum |
| P6 | UE5 完整模式、模型推論、Replay UI |

UE5 Core 串接與 ONNX inference 以**早期 feasibility spike** 驗證，不等到 P6。每組角色在代表性地圖／seeds 上測試，並交換出生側；整體追求 50:50，允許地圖偏好。本階段不強制設定每張地圖的勝率門檻。

## 4. GitHub conventions

請以 [CONTRIBUTING.md](../CONTRIBUTING.md) 為準。**不使用 `develop`**；`main` 是唯一長期分支。所有程式與規格改動透過 feature branch → PR → review/CI → merge commit（保留完整 commit 歷史，不使用 squash）。Commit 使用 Conventional Commits；Issue 以 Type／Area／Priority 分類，於內文 `## Classification` 標註即可，repository labels 為可選。PR 若影響行為、流程、版本、指令或檔案位置，須在同一個 PR 內把 README、spec、ADR 等文件更新到 merge 後的狀態。Release tag 採 `v0.1.0` 等版本號。

## 5. 第一批 Issues：8 張

這是已核准的第一批工作範圍，**實際 Issue 編號以 GitHub 回傳為準**；後續 backlog 分批產生，不直接把舊版 46 個條目全部建立。

1. `docs: establish project conventions and specifications` — 規格及協作文件（Issue #1）。
2. `build: initialize C++ project and CI` — headless Core 與自動化 build/test 骨架。
3. `feat: implement deterministic world simulation` — `reset(seed, config)`、`step(actions)` 與固定 dt。
4. `feat: implement robot configuration and actions` — robot configs、18 actions、正規化與驗證。
5. `feat: implement kinematic arena and chained box pushing` — 箱組連鎖、推動減速、速度向量 clamp、碰撞測試。
6. `feat: implement combat and match resolution` — 發射冷卻、掩體減傷、回血與同步死亡／超時。
7. `feat: implement player controls and debug viewer` — 雙人操作、場景與戰鬥狀態可視化。
8. `test: verify gameplay rules and deterministic replay` — 固定 seed/replay 與跨模組的機制驗收。

本批刻意不含正式 DQN、最終角色數值平衡或 UE5 完整整合。

## Windows 正式版資料位置

Win64 Shipping 版直接執行 `Play/RLOOP_RobotArena.exe` 或 `Play/Windows/RLOOP_RobotArena.exe`。兩種目錄結構都以 `Play` 的上層為資料根目錄，和 Editor 共用 `Models/<matchup>/` 及 `Maps/Maps.json`。新增與刪除地圖會寫入同一份受 Git 追蹤的檔案，同一時間只允許一個寫入者。缺少或損壞的共用資料不會改由舊包的副本替代。Replay 沿用各執行環境的 Saved/Replays，刪除保護只涵蓋該環境可見的重播。

Win64 Shipping 仍會打包原生 ONNX Runtime 和相關聲明，不再複製地圖與模型。交付時需一起提供 `Play/`、`Maps/` 和 `Models/`。放在上述兩種目錄以外的 Shipping 版本使用封裝專案目錄，需自行提供該目錄下的地圖與模型。

## 內部測試打包流程（#80）

早期 Win64 Development 測試候選版使用 `Scripts/PackageInternal.ps1` 直接從當下已存檔的 working tree 建置（不限制 Git status）、執行已啟用的 headless tests、Cook Arena、驗證鬆散 ONNX/JSON 與 Native ORT DLL/授權文件的 staged bytes，並輸出完整 ZIP、SHA-256 及版本 manifest。遊戲維護者通過離線 smoke test 與公開再散布授權檢查後，手動用 `Scripts/PublishPlaytest.ps1` 更新 `Playtest/Latest/Game.zip`（Git LFS）及 `VERSION.json`，再以僅包含兩個發布檔案的額外 commit 提交，遵守既有 PR 規範。課堂專案目前為公開 repository，測試包非存取受限。組員獨立維護根目錄 Models，執行 `Playtest/Play.bat` 自動同步至本機解壓遊戲；模型更新不觸發遊戲打包。流程與驗收紀錄見 [內部打包指南](internal-packaging.md)。此流程不代表 #80 完整驗收或 Shipping 已驗證。

Fab 等本機素材無須分類、提交或 stash；打包與發布不檢查 Git 是否乾淨，也不要求素材白名單或來源可重現性。HEAD 僅供參考，manifest 標記 working-tree build；以 `git commit --only` 指定 ZIP 與 VERSION.json，保留其他 staged/unstaged 變更。仍須通過實際編譯、打包及發布授權檢查。

Playtest 啟動器預設使用 `-dx11` 作為 Win64 測試相容性措施；首次打包候選版預設 DX12 啟動出現陣列越界 assertion，維護者回報 DX11 可正常啟動。DX12 根因尚未定位，不修改 Editor 的預設 RHI。
