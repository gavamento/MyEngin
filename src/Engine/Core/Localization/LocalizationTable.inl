// LocalizationTable.inl — UI 文字列の単一情報源。1 行 = 1 文字列。
//
//   MYE_STR(<StrId>, <English>, <日本語>)
//
// Localization.h が enum を、Localization.cpp が 2 本の配列をここから生成する。
// ja を書き忘れるとマクロの引数不足でコンパイルエラーになる = 網羅性が保証される。
//
// 規約 (tools\check_rules.ps1 の規則 10 が機械検査する):
//   1. en / ja とも空文字列にしない
//   2. "###" を含む行は "###" 以降 (= ImGui の ID) が en と ja で完全一致すること。
//      ImHashStr は "###" でハッシュをシードに戻すので、表示名だけが変わり ID は不変になる。
//      ウィンドウ名の ID は既存の英語名と 1 バイトも変えてはならない — imgui.ini /
//      DockBuilderDockWindow / layouts の panels.json がこの文字列で参照している
//   3. 変換指定子 (%s / %d …) の並びが en と ja で一致すること。MSVC の printf は
//      POSIX の位置指定 ("%1$s") に非対応なので、言語で語順を変えることはできない
//
// Tr() の戻り値を printf 系 (ImGui::Text / TextDisabled / SetTooltip …) の
// **書式引数** に渡してはいけない。訳文中の % がそのまま変換指定子として解釈される。
// TextUnformatted(Tr(X)) か Text("%s", Tr(X)) を使うこと。

// ---- ウィンドウ名 (M47a) ----
// "###" の右辺は既存のウィンドウ ID (英語名) そのまま。変更禁止。
MYE_STR(Win_Hierarchy,        "Hierarchy###Hierarchy",                 "ヒエラルキー###Hierarchy")
MYE_STR(Win_Inspector,        "Inspector###Inspector",                 "インスペクター###Inspector")
MYE_STR(Win_Console,          "Console###Console",                     "コンソール###Console")
MYE_STR(Win_Scene,            "Scene###Scene",                         "シーン###Scene")
MYE_STR(Win_Game,             "Game###Game",                           "ゲーム###Game")
MYE_STR(Win_Assets,           "Assets###Assets",                       "アセット###Assets")
MYE_STR(Win_Animation,        "Animation###Animation",                 "アニメーション###Animation")
MYE_STR(Win_Animator,         "Animator###Animator",                   "アニメーター###Animator")
MYE_STR(Win_AnimPreview,      "Animation Preview###AnimPreview",       "アニメプレビュー###AnimPreview")
MYE_STR(Win_Search,           "Search###Search",                       "検索###Search")
MYE_STR(Win_Profiler,         "Profiler###Profiler",                   "プロファイラー###Profiler")
MYE_STR(Win_PerformanceCompare, "Performance Compare###Performance Compare",
                                "性能比較検証###Performance Compare")
MYE_STR(Win_ParticleSettings, "Particle Settings###Particle Settings", "パーティクル設定###Particle Settings")
MYE_STR(Win_SoundGenerator,   "Sound Generator###Sound Generator",     "サウンドジェネレーター###Sound Generator")
MYE_STR(Win_AudioMixer,       "Audio Mixer###Audio Mixer",             "オーディオミキサー###Audio Mixer")
MYE_STR(Win_ProjectSettings,  "Project Settings###Project Settings",   "プロジェクト設定###Project Settings")
MYE_STR(Win_BuildSettings,    "Build Settings###Build Settings",       "ビルド設定###Build Settings")
MYE_STR(Win_Stats,            "Stats###Stats",                         "統計###Stats")
MYE_STR(Win_Timeline,         "Timeline###Timeline",                   "タイムライン###Timeline")

// ---- タイトルを表示するモーダル (M47a) ----
// ID は OpenPopup / BeginPopupModal の両方が Tr() を通すので "###" 右辺は自由に決めてよい。
// "###" を付けるのは、開いている最中に言語を切り替えてもモーダルが閉じないようにするため。
MYE_STR(Popup_UnsavedChanges, "Unsaved Changes###UnsavedChanges", "未保存の変更###UnsavedChanges")
MYE_STR(Popup_SaveLayout,     "Save Layout###SaveLayout",         "レイアウトを保存###SaveLayout")
MYE_STR(Popup_DeleteProject,  "Delete Project###DeleteProject",   "プロジェクトを削除###DeleteProject")
MYE_STR(Popup_RenameProject,  "Rename Project###RenameProject",   "プロジェクト名を変更###RenameProject")
MYE_STR(Popup_Error,          "Error###Error",                    "エラー###Error")
MYE_STR(Popup_RenameAsset,    "Rename Asset###RenameAsset",       "アセット名を変更###RenameAsset")
MYE_STR(Popup_ImportSettings, "Import Settings###ImportSettings", "インポート設定###ImportSettings")
MYE_STR(Popup_CreateAsset,    "Create Asset###CreateAsset",       "アセットを作成###CreateAsset")

// ---- 言語切替 (M47a) ----
// 言語名はどちらのモードでも自国語で出すのが慣例 (Unity / VS Code 等と同じ)
MYE_STR(Menu_Language,        "Language", "言語")
MYE_STR(Menu_LangJapanese,    "日本語",   "日本語")
MYE_STR(Menu_LangEnglish,     "English",  "English")

// ---- メニューバー (M47b) ----
// 訳語は Unity 日本語版に合わせる。固有名詞・略語 (Forward / Deferred / SSAO / GPU /
// SVGF / BVH / GI / spp …) は英語のまま置く
MYE_STR(Menu_File,            "File",              "ファイル")
MYE_STR(Menu_NewScene,        "New Scene",         "新規シーン")
MYE_STR(Menu_OpenScene,       "Open Scene...",     "シーンを開く...")
MYE_STR(Menu_SaveScene,       "Save Scene",        "シーンを保存")
MYE_STR(Menu_SaveSceneAs,     "Save Scene As...",  "名前を付けてシーンを保存...")
MYE_STR(Menu_BuildSettings,   "Build Settings...", "ビルド設定...")
MYE_STR(Menu_ProjectSettings, "Project Settings...", "プロジェクト設定...")
MYE_STR(Menu_Exit,            "Exit",              "終了")
MYE_STR(Menu_Help,            "Help",              "ヘルプ")
MYE_STR(Menu_CheckUpdates,    "Check for Updates...", "更新を確認...")
MYE_STR(Menu_About,           "About MyEngine",    "MyEngine について")
MYE_STR(Menu_View,            "View",              "表示")
MYE_STR(Menu_Edit,            "Edit",              "編集")
MYE_STR(Menu_Undo,            "Undo",              "元に戻す")
MYE_STR(Menu_Redo,            "Redo",              "やり直す")
MYE_STR(Menu_GameObject,      "GameObject",        "ゲームオブジェクト")
MYE_STR(Menu_Window,          "Window",            "ウィンドウ")
MYE_STR(Menu_ResetLayout,     "Reset Layout",      "レイアウトをリセット")

MYE_STR(Menu_Forward,         "Forward",           "Forward")
MYE_STR(Menu_Deferred,        "Deferred",          "Deferred")
MYE_STR(Menu_Rendering,       "Rendering",         "レンダリング")
MYE_STR(Menu_Shadows,         "Shadows",           "影")
MYE_STR(Menu_Ssao,            "SSAO (Deferred)",   "SSAO (Deferred)")
MYE_STR(Menu_GpuInstancing,   "GPU Instancing",    "GPU インスタンシング")
MYE_STR(Menu_Occlusion,       "GPU Occlusion Culling", "GPU オクルージョンカリング")
MYE_STR(Menu_PostFx,          "Post FX",           "ポストエフェクト")
// M90f: 遠いスキンのアニメ更新を間引く (描画専用)
MYE_STR(Menu_OcclusionHint,   "Saved to the project (project_settings.json). The --no-occlusion option overrides it at launch without saving",
                              "プロジェクト (project_settings.json) に保存されます。起動時の --no-occlusion は保存せずに上書きします")
// M99: Rendering > カリング サブメニュー
MYE_STR(Menu_Culling,         "Culling",           "カリング")
MYE_STR(Menu_CullFrustum,     "Frustum Culling",   "視錐台カリング")
MYE_STR(Menu_CullFrustumHint, "Saved to the project (project_settings.json). The --no-frustum-culling option overrides it at launch without saving. Off still draws the same picture; only the draw calls grow",
                              "プロジェクト (project_settings.json) に保存されます。起動時の --no-frustum-culling は保存せずに上書きします。OFF でも絵は同じで、ドローコールだけが増えます")
MYE_STR(Menu_CullDistance,    "Distance Culling",  "距離カリング")
MYE_STR(Menu_CullDistanceHint, "Saved to the project (project_settings.json). The --no-distance-culling option overrides it at launch without saving. Takes effect once a max draw distance is set",
                              "プロジェクト (project_settings.json) に保存されます。起動時の --no-distance-culling は保存せずに上書きします。最大描画距離を設定すると効きます")
MYE_STR(Menu_CullSize,        "Screen Size Culling", "画面サイズカリング")
MYE_STR(Menu_CullSizeHint,    "Saved to the project (project_settings.json). The --no-size-culling option overrides it at launch without saving. Drops objects smaller than the minimum screen size",
                              "プロジェクト (project_settings.json) に保存されます。起動時の --no-size-culling は保存せずに上書きします。最小画面サイズより小さい物を落とします")
MYE_STR(Menu_CullSceneView,   "Apply Game Culling to Scene View", "Scene View にもゲームのカリングを掛ける")
MYE_STR(Menu_CullSceneViewHint, "Not saved (this session only). Applies the distance and screen size culling to the Scene View too. Off by default so distant objects stay selectable while editing",
                              "保存されません (このセッションだけ)。距離・画面サイズのカリングを Scene View にも掛けます。既定は OFF で、編集中に遠い物が消えて選べなくなるのを避けます")
MYE_STR(Menu_CullFreeze,      "Freeze Culling Camera", "カリング用カメラを固定")
MYE_STR(Menu_CullFreezeHint,  "Not saved (this session only). Each view keeps the camera it had when this was turned on and decides frustum, distance and screen size culling from it, so you can move the camera and see what was dropped. The drawing camera, LOD, light selection, shadows, occlusion and terrain keep using the current camera. The frozen frustum is drawn as white lines. Turn it off to release",
                              "保存されません (このセッションだけ)。ON にしたときの各ビューのカメラを控え、視錐台・距離・画面サイズの判定をその控えで行うので、カメラを動かして落とされた物を確かめられます。描画のカメラ・LOD・ライト選別・影・オクルージョン・地形は今のカメラのままです。固定した視錐台は白い線で描きます。OFF で解除します")
MYE_STR(Menu_CullDebug,       "Show Culled Objects", "落とした物を表示")
MYE_STR(Menu_CullDebugHint,   "Not saved (this session only). Draws the bounds of dropped meshes by reason: yellow = frustum, blue = distance, green = screen size, red = occlusion. Occlusion boxes cost a GPU readback while this is on. At most 4096 boxes are drawn",
                              "保存されません (このセッションだけ)。落としたメッシュの境界を理由別の色で描きます: 黄 = 視錐台、青 = 距離、緑 = 画面サイズ、赤 = オクルージョン。ON の間はオクルージョンの箱のために GPU の読み戻しが走ります。描く箱は最大 4096 個です")
MYE_STR(Menu_CullDebugOverflow, "%d boxes were not drawn (limit 4096)", "描かなかった箱: %d 個 (上限 4096)")
MYE_STR(Menu_AnimUro,        "Distant Animation Throttling (URO)", "遠いキャラのアニメ更新を間引く (URO)")
// M90e: メッシュ LOD の描画設定 (.meta で段を作ったモデルだけに効く)
MYE_STR(Menu_Lod,             "Mesh LOD",          "メッシュ LOD")
MYE_STR(Menu_LodBias,         "LOD Bias",          "LOD バイアス")
MYE_STR(Menu_LodForce,        "Force Stage",       "段を固定")
MYE_STR(Menu_LodAuto,         "Auto",              "自動")
MYE_STR(Menu_LodStage,        "Stage",             "段")
MYE_STR(Menu_RtGi,            "RT GI (Deferred)",  "RT GI (Deferred)")
MYE_STR(Menu_RtShadow,        "RT Shadow (Deferred)",     "RT 影 (Deferred)")
MYE_STR(Menu_RtReflection,    "RT Reflection (Deferred)", "RT 反射 (Deferred)")
// M55c: velocity バッファ (GBuffer RT4) の可視化
MYE_STR(Taa_VelocityDebug,    "Velocity Buffer (Deferred)", "velocity バッファ (Deferred)")
// M55d: TAA 本体。カメラジッタもこのトグルと連動する (片方だけ on にはできない)
MYE_STR(Taa_Enable,           "TAA (Deferred)",             "TAA (Deferred)")
// M56c: HZB (min-Z ピラミッド) の可視化。
// Hzb_DebugMip は「訳文自体が書式」の正当な用法 (規則 10-a が明示的に許している形)。
// %d の並びは en / ja で一致必須 — 規則 10-b が機械検査している
MYE_STR(Hzb_Debug,            "HZB (Deferred)",             "HZB (Deferred)")
MYE_STR(Hzb_DebugOff,         "Off",                        "オフ")
MYE_STR(Hzb_DebugMip,         "Mip %d",                     "ミップ %d")
// M56d: SSR (スクリーンスペース反射)
MYE_STR(Ssr_Enable,           "SSR (Deferred)",             "SSR (Deferred)")
// M56e: 反射プローブのシーンキャプチャ。
// ★Probe_BakeHere は**トグルではなくボタン**の文言 — 自動ベイクの口はどこにも無い
MYE_STR(Probe_BakeHere,       "Bake Reflection Probe Here",      "反射プローブをここでベイク")
MYE_STR(Probe_Preview,        "Reflection Probe###ProbePreview", "反射プローブ###ProbePreview")
MYE_STR(Probe_NotBaked,       "Nothing baked yet.",              "まだベイクしていません")
MYE_STR(Probe_Position,       "Position: %.2f, %.2f, %.2f",      "位置: %.2f, %.2f, %.2f")
MYE_STR(Probe_BakeMs,         "Bake: %.1f ms (CPU)",             "ベイク: %.1f ms (CPU)")
MYE_STR(Probe_HdrNote,        "Raw HDR capture (linear, not tone mapped)",
                              "生 HDR キャプチャ (リニア、トーンマップ無し)")
MYE_STR(Probe_Baked,          "Reflection probe baked",          "反射プローブを焼きました")
MYE_STR(Probe_BakeFailed,     "Reflection probe bake failed",    "反射プローブのベイクに失敗しました")
// M56f: シーンに置いた ReflectionProbeComponent の一括ベイク (これも明示ボタン)
MYE_STR(Probe_BakeAll,        "Bake All Reflection Probes",      "すべての反射プローブをベイク")
MYE_STR(Probe_ClearBaked,     "Discard Baked Probes",            "焼いたプローブを破棄")
MYE_STR(Probe_BakedAll,       "Scene reflection probes baked",   "シーンの反射プローブを焼きました")
MYE_STR(Probe_BakeAllFailed,  "No reflection probe was baked",   "反射プローブを焼けませんでした")
MYE_STR(Probe_SetCount,       "Baked probes: %d",                "焼いたプローブ: %d 個")
MYE_STR(Probe_PreviewIndex,   "Probe###ProbePreviewIndex",       "プローブ###ProbePreviewIndex")

// ---- 影 (M54e)。View > 影 サブメニュー ----
// 統計行の書式指定子の並びは en / ja で一致必須 (規則 10 が機械検査する)
MYE_STR(Shadow_Directional,   "Directional (CSM)",                    "平行光 (CSM)")
MYE_STR(Shadow_LocalLights,   "Local Lights (Spot / Point)",          "局所ライト (スポット / 点)")
MYE_STR(Shadow_AtlasStats,    "Atlas: %d tiles, %d draws (%d culled)", "アトラス: %d タイル / %d 描画 (%d 省略)")
MYE_STR(Shadow_AtlasGpu,      "GPU: CSM %.2f ms / atlas %.2f ms",     "GPU: CSM %.2f ms / アトラス %.2f ms")
MYE_STR(Shadow_AtlasIdle,     "Atlas: unused (no local shadow caster)", "アトラス: 未使用 (影を投げる局所ライトなし)")

// ---- ボリュメトリックフォグ (M57e)。View > レンダリング の入れ子サブメニュー。
//      書式指定子の並びは en / ja で一致必須 ----
MYE_STR(Froxel_Menu,          "Volumetric Fog",                       "ボリュメトリックフォグ")
MYE_STR(Froxel_Enable,        "Enabled",                              "有効")
MYE_STR(Froxel_Temporal,      "Temporal Accumulation",                "テンポラル蓄積")
MYE_STR(Froxel_Density,       "Density (1/m)###Froxel_Density",       "密度 (1/m)###Froxel_Density")
MYE_STR(Froxel_Anisotropy,    "Anisotropy (g)###Froxel_Anisotropy",   "異方性 (g)###Froxel_Anisotropy")
MYE_STR(Froxel_Grid,          "Grid: %d x %d x %d (%d cells)",        "グリッド: %d x %d x %d (%d セル)")
MYE_STR(Froxel_Gpu,           "GPU: inject %.2f / temporal %.2f / integrate %.2f ms",
                                                                      "GPU: 注入 %.2f / テンポラル %.2f / 積分 %.2f ms")
MYE_STR(Froxel_GodrayOff,     "God rays are auto-disabled while this is on",
                                                                      "有効の間はゴッドレイを自動で降ろします")

MYE_STR(Menu_RtDebug,         "RT Debug (Deferred)",   "RT デバッグ (Deferred)")
MYE_STR(Menu_RtDbgOff,        "Off",                   "オフ")
MYE_STR(Menu_RtDbgBvhHeat,    "BVH Heatmap",           "BVH ヒートマップ")
MYE_STR(Menu_RtDbgNormals,    "Hit Normals",           "ヒット法線")
MYE_STR(Menu_RtDbgInstanceId, "Instance ID",           "インスタンス ID")
MYE_STR(Menu_RtDbgRawGi,      "Raw GI (1spp)",         "生 GI (1spp)")
MYE_STR(Menu_RtDbgAccumGi,    "Accumulated GI",        "蓄積 GI")
MYE_STR(Menu_RtDbgHistory,    "History Length",        "履歴長")
MYE_STR(Menu_RtDbgSvgfGi,     "Denoised GI (SVGF)",    "デノイズ後 GI (SVGF)")
MYE_STR(Menu_RtDbgVariance,   "Variance",              "分散")
MYE_STR(Menu_RtDbgShadowVis,  "RT Shadow Visibility",  "RT 影の可視率")
MYE_STR(Menu_RtDbgRawRefl,    "Raw Reflection (1spp)", "生の反射 (1spp)")
MYE_STR(Menu_RtDbgSvgfRefl,   "Denoised Reflection",   "デノイズ後の反射")
// M67: 一次ヒットの ReflectionClass を色分け (赤=Hero / 橙=Character / 黄=Vehicle /
// 水色=Prop / 灰=Default / 黒=空)。Material → RtInstance の配管の目視確認用
MYE_STR(Menu_RtDbgReflClass,  "Reflection Class (primary)", "反射クラス (一次ヒット)")
// M67d: ReSTIR の reservoir (12 = 統合済みサンプル数 M / 14 = 反射像側のクラス色)。
// どちらも RT 反射のパスが作る面を映すので --rt-refl と併用する
MYE_STR(Menu_RtDbgReservoirM, "Reservoir M (ReSTIR)",       "reservoir の M (ReSTIR)")
MYE_STR(Menu_RtDbgReflClassRefl, "Reflection Class (reflected)", "反射クラス (反射像側)")
MYE_STR(Menu_RtScale100,      "Scale 100%",            "解像度 100%")
MYE_STR(Menu_RtScale50,       "Scale 50%",             "解像度 50%")
MYE_STR(Menu_RtScale25,       "Scale 25%",             "解像度 25%")
MYE_STR(Menu_RtBounce1,       "1 bounce",              "1 バウンス")
MYE_STR(Menu_RtBounce2,       "2 bounces",             "2 バウンス")
MYE_STR(Menu_RtTemporal,      "Temporal Accumulation", "テンポラル蓄積")
MYE_STR(Menu_RtSvgf,          "SVGF Spatial Filter",   "SVGF 空間フィルタ")
// M67d: ReSTIR (反射サンプルの時空間再利用)。RT 反射が前提で、off なら再利用なしの RT 反射
MYE_STR(Menu_RtRestir,        "ReSTIR Reflection",     "ReSTIR 反射")
// タグによる RT の一括 ON/OFF 規則 (project_settings.json の rayTracingTags に保存)
MYE_STR(Menu_RtReceiverTags,  "RT Receiver Tag Rules", "RT を受けるタグ規則")
MYE_STR(Menu_RtSceneTags,     "RT Scene Tag Rules",    "RT に映るタグ規則")
MYE_STR(Menu_RtTagsAll,       "Clear all rules",       "規則をすべて外す")
MYE_STR(Menu_RtRuleNone,      "None",                  "なし")
MYE_STR(Menu_RtRuleOn,        "On",                    "ON")
MYE_STR(Menu_RtRuleOff,       "Off",                   "OFF")
MYE_STR(Menu_RtTagsNoNames,   "No tag names yet (Project Settings > Tags)",
                              "タグ名が未登録です (プロジェクト設定 > タグ)")
MYE_STR(Menu_RtReceiverHint,  "Applies to objects without their own RayTracing setting (parent tags count, Off wins). Default: off",
                              "個別設定 (レイトレーシング) の無い物に効きます (親のタグも含む、OFF 優先)。既定は OFF")
MYE_STR(Menu_RtSceneHint,     "Applies to objects without their own RayTracing setting (parent tags count, Off wins). Default: off",
                              "個別設定 (レイトレーシング) の無い物に効きます (親のタグも含む、OFF 優先)。既定は OFF")
// Inspector の RayTracing: 実効値と、それがどこで決まったか
MYE_STR(Insp_RtEffective,     "Effective",             "実効")
MYE_STR(Insp_RtInScene,       "In BVH",                "BVH に入る")
MYE_STR(Insp_RtReceiver,      "Receives RT",           "RT を受ける")
MYE_STR(Insp_RtFromSelf,      "this object",           "この物の設定")
MYE_STR(Insp_RtFromParent,    "parent",                "親")
MYE_STR(Insp_RtFromTag,       "tag",                   "タグ")
MYE_STR(Insp_RtFromDefault,   "default",               "既定")
MYE_STR(Insp_RtLanesOff,      "RT lanes are off (View > Rendering)",
                              "RT のレーンが全部 off です (表示 > レンダリング)")
// M67f: ReSTIR のチューニング (非永続。既定の出所は RtTypes.h の定数表)。
// ★"###" の右辺は両言語で一致・テーブル内で一意。クラス表の 3 本は 5 行で
//   同じラベルを使い回すので、呼ぶ側が PushID(cls) で ID を分ける
MYE_STR(Restir_Menu,          "ReSTIR Tuning",         "ReSTIR の調整")
MYE_STR(Restir_Spatial,       "Spatial reuse",         "空間再利用")
MYE_STR(Restir_VisRay,        "Visibility ray",        "可視レイ")
MYE_STR(Restir_ClassOverride, "Class override",        "クラス上書き")
MYE_STR(Restir_ClassOff,      "Off (use material)",    "Off (マテリアルの値)")
// M67h: クラス表 5 行 × 3 スライダは親メニューに並べると 1400x900 窓で下端が切れる
// (Reset と GPU 時間が見えなくなる) ので、子メニューにしてある。その子メニュー名
MYE_STR(Restir_ClassTable,    "Class table",           "クラス表")
MYE_STR(Restir_Radius,        "radius px###RsRadius",  "半径 px###RsRadius")
MYE_STR(Restir_Taps,          "taps###RsTaps",         "タップ数###RsTaps")
MYE_STR(Restir_MCap,          "M cap###RsMCap",        "M 上限###RsMCap")
MYE_STR(Restir_AlphaRef,      "radius alpha ref",      "半径の α 基準")
MYE_STR(Restir_SvgfHistory,   "SVGF history",          "SVGF 履歴長")
MYE_STR(Restir_Atrous,        "A-Trous iterations",    "A-Trous 反復回数")
MYE_STR(Restir_Reset,         "Reset to defaults",     "既定に戻す")
MYE_STR(Restir_Gpu,           "restir %.3f ms",        "restir %.3f ms")
MYE_STR(Menu_RtFreezeSeed,    "Freeze Seed",           "シード固定")

// ---- ツールバー (M47b) ----
MYE_STR(Tool_TipMove,         "Move (W)",                     "移動 (W)")
MYE_STR(Tool_TipRotate,       "Rotate (E)",                   "回転 (E)")
MYE_STR(Tool_TipScale,        "Scale (R)",                    "拡縮 (R)")
MYE_STR(Tool_TipGizmoSpace,   "Toggle gizmo space",           "ギズモの座標系を切替")
MYE_STR(Tool_TipPlay,         "Play",                         "再生")
MYE_STR(Tool_TipStop,         "Stop (changes are discarded)", "停止 (変更は破棄されます)")
MYE_STR(Tool_TipPause,        "Pause / Resume",               "一時停止 / 再開")
MYE_STR(Tool_TipStep,         "Step one tick",                "1 tick 進める")
MYE_STR(Tool_TipPauseLockedNet, "Pause / Step are disabled while connected to a server (the server never pauses). Stop leaves the session", "サーバに接続中は一時停止 / ステップを使えません (サーバは止まらないため)。停止でセッションを抜けます")
MYE_STR(Tool_TipStopNet,      "Stop: leave the session (sends Bye)", "停止: セッションを抜けます (Bye を送ります)")
MYE_STR(Tool_TipPlayLockedNet, "Disabled while connected to a server. After leaving, restart the client from the Network window to rejoin", "サーバ接続中は使えません。抜けたあとは Network 窓から接続し直してください")
MYE_STR(Tool_SpaceLocal,      "Local",                        "ローカル")
MYE_STR(Tool_SpaceWorld,      "World",                        "ワールド")
MYE_STR(Tool_TipLayouts,      "Layouts",                      "レイアウト")

// ---- ステータスバー (M47b) ----
MYE_STR(Status_Playing,       "PLAYING",  "再生中")
MYE_STR(Status_Paused,        "PAUSED",   "一時停止")
MYE_STR(Status_Editing,       "EDITING",  "編集中")
// snprintf の書式。変換指定子の並びは規則 10 が en/ja 一致を機械検査する
MYE_STR(Status_Info,          "%s%s%s | %u entities | %.0f FPS | ",
                              "%s%s%s | %u エンティティ | %.0f FPS | ")
MYE_STR(Status_TipConsole,    "Click to open the Console", "クリックで Console を開く")

// ---- レイアウト (M47b) ----
MYE_STR(Layout_Tip,           "Layouts (save / switch)",       "レイアウト (保存/切替)")
MYE_STR(Layout_Save,          "Save Layout...",                "レイアウトを保存...")
MYE_STR(Layout_Delete,        "Delete",                        "削除")
MYE_STR(Layout_ResetDefault,  "Reset (default)",               "リセット (既定)")
MYE_STR(Layout_OverwriteNote, "An existing layout with the same name is overwritten",
                              "同名レイアウトは上書きされます")
MYE_STR(Layout_NameField,     "Name",                          "名前")

// ---- 汎用ボタン (M47b) ----
MYE_STR(Common_Save,          "Save",    "保存")
MYE_STR(Common_Cancel,        "Cancel",  "キャンセル")
MYE_STR(Common_Ok,            "OK",      "OK")
MYE_STR(Common_Delete,        "Delete",  "削除")
MYE_STR(Common_Rename,        "Rename",  "名前を変更")
MYE_STR(Common_Create,        "Create",  "作成")
MYE_STR(Common_Apply,         "Apply",   "適用")
MYE_STR(Common_Close,         "Close",   "閉じる")
MYE_STR(Common_None,          "  (none)", "  (なし)")

// ---- ヒエラルキー (M47b) ----
MYE_STR(Hier_Create,          "Create",         "作成")
MYE_STR(Hier_CreatePrefab,    "Create Prefab",  "プレハブを作成")
MYE_STR(Hier_Delete,          "Delete",         "削除")
MYE_STR(Hier_PartLockedShort, "locked: prefab part", "ロック中: プレハブの部位")
// ---- プレハブ UX (M50b) ----
MYE_STR(Popup_CreatePrefab,   "Create Prefab###CreatePrefab", "プレハブを作成###CreatePrefab")
MYE_STR(Hier_PrefabFormat,    "format",         "形式")
MYE_STR(Hier_UnpackPrefab,    "Unpack Prefab",  "プレハブを解除")
MYE_STR(Hier_UnpackNested,    "unpack the outer instance first", "先に外側のインスタンスを解除してください")
MYE_STR(Popup_UnpackPrefab,   "Unpack Prefab###UnpackPrefab", "プレハブを解除###UnpackPrefab")
MYE_STR(Unpack_ConfirmBody,   "'%s' will be detached from its prefab.\n"
                              "Part structure locks are released and base updates will no longer propagate.\n"
                              "Inner prefab instances stay intact.",
                              "'%s' をプレハブから切り離します。\n"
                              "部位の構造ロックは外れ、ベース更新はもう伝播しません。\n"
                              "内側のプレハブインスタンスはそのまま残ります。")
MYE_STR(Log_Unpacked,         "unpacked prefab instance: %s", "プレハブインスタンスを解除しました: %s")

// ---- コンソール (M47b) ----
MYE_STR(Console_Clear,        "Clear",       "クリア")
MYE_STR(Console_Trace,        "Trace",       "Trace")
MYE_STR(Console_Info,         "Info",        "Info")
MYE_STR(Console_Warn,         "Warn",        "Warn")
MYE_STR(Console_Error,        "Error",       "Error")
MYE_STR(Console_Collapse,     "Collapse",    "集約")
MYE_STR(Console_AutoScroll,   "Auto-scroll", "自動スクロール")

// ---- ゲームビュー (M47b) ----
MYE_STR(GameView_Stats,       "Stats", "統計")
// ---- ゲームビューの解像度 (M111) ----
MYE_STR(GameView_ResFree,       "Free",                 "フリー")
MYE_STR(GameView_ResRatios,     "Aspect ratio",         "比率")
MYE_STR(GameView_ResFixed,      "Fixed resolution",     "固定解像度")
MYE_STR(GameView_ResUser,       "Custom",               "ユーザー定義")
MYE_STR(GameView_ResPortrait,   "(portrait)",           "(縦持ち)")
MYE_STR(GameView_ResUltrawide,  "(21:9)",               "(21:9)")
MYE_STR(GameView_ResAdd,        "Add...",               "追加...")
MYE_STR(GameView_ResAddTitle,   "Add a resolution",     "解像度を追加")
MYE_STR(GameView_ResName,       "Name",                 "名前")
MYE_STR(GameView_ResKind,       "Kind",                 "種類")
MYE_STR(GameView_ResKindRatio,  "Aspect ratio",         "比率")
MYE_STR(GameView_ResKindFixed,  "Fixed resolution",     "固定解像度")
MYE_STR(GameView_ResWidth,      "Width",                "幅")
MYE_STR(GameView_ResHeight,     "Height",               "高さ")
MYE_STR(GameView_ResNameInUse,  "The name is empty or already used.", "名前が空か、既に使われています")
MYE_STR(GameView_ResShrunk,     "Scaled down",          "縮小")
MYE_STR(GameView_ResDeleteTip,  "Delete the selected custom resolution.", "選択中のユーザー定義を削除します")

// ---- 検索 (M47b) ----
MYE_STR(Search_Entities,      "Entities", "エンティティ")
MYE_STR(Search_Assets,        "Assets",   "アセット")
MYE_STR(Search_RefsToSel,     "References to selection", "選択への参照")
MYE_STR(Search_SelectHint,    "  (select an entity to find who references it)",
                              "  (エンティティを選ぶと、それを参照している側を探します)")
MYE_STR(Search_WhoRefs,       "who references '%s':", "'%s' を参照しているもの:")
MYE_STR(Search_NoRefs,        "  (no references)", "  (参照なし)")

// ---- プロファイラ (M47b) ----
MYE_STR(Prof_FrameSummary, "frame %.2f ms (%.0f fps)", "フレーム %.2f ms (%.0f fps)")
MYE_STR(Prof_SummarySplit, "CPU %.2f / GPU %.2f / present %.2f / other %.2f ms", "CPU %.2f / GPU %.2f / Present %.2f / その他 %.2f ms")
MYE_STR(Prof_Pause, "Pause###ProfPause", "一時停止###ProfPause")
MYE_STR(Prof_Resume, "Resume###ProfResume", "再開###ProfResume")
MYE_STR(Prof_PausedAt, "paused at frame %llu (tick %llu)", "停止中: フレーム %llu (tick %llu)")
MYE_STR(Prof_AvgWindow, "Average###ProfAvg", "平均###ProfAvg")
MYE_STR(Prof_AvgInstant, "this frame only", "瞬間値")
MYE_STR(Prof_AvgFrames, "%d frames", "%d フレーム")
MYE_STR(Prof_HideZero, "Hide zero rows###ProfHideZero", "0 の行を隠す###ProfHideZero")
MYE_STR(Prof_SortByCost, "Heaviest first###ProfSort", "重い順###ProfSort")
MYE_STR(Prof_Filter, "filter by name", "名前で絞り込み")
MYE_STR(Prof_TabOverview, "Overview###ProfTabOverview", "概要###ProfTabOverview")
MYE_STR(Prof_TabCpu, "CPU###ProfTabCpu", "CPU###ProfTabCpu")
MYE_STR(Prof_TabGpu, "GPU###ProfTabGpu", "GPU###ProfTabGpu")
MYE_STR(Prof_TabRender, "Rendering###ProfTabRender", "描画###ProfTabRender")
MYE_STR(Prof_TabSystems, "Systems###ProfTabSystems", "システム###ProfTabSystems")
MYE_STR(Prof_ColName, "Name", "名前")
MYE_STR(Prof_ColNow, "Now ms", "今回 ms")
MYE_STR(Prof_ColAvg, "Avg ms", "平均 ms")
MYE_STR(Prof_ColMax, "Max ms", "最大 ms")
MYE_STR(Prof_ColSelf, "Self ms", "自身 ms")
MYE_STR(Prof_ColCalls, "Calls", "回数")
MYE_STR(Prof_ColShare, "Share of frame", "フレーム比")
MYE_STR(Prof_ColKind, "Kind", "種別")
MYE_STR(Prof_ColItem, "Item", "項目")
MYE_STR(Prof_ColValue, "Value", "値")
MYE_STR(Prof_KindCpu, "CPU", "CPU")
MYE_STR(Prof_KindGpu, "GPU", "GPU")
MYE_STR(Prof_KindPhase, "Phase", "フェーズ")
MYE_STR(Prof_PhaseReload, "hot reload", "ホットリロード")
MYE_STR(Prof_PhaseTick, "ticks", "tick")
MYE_STR(Prof_PhaseRenderCpu, "render (CPU)", "描画 (CPU)")
MYE_STR(Prof_PhaseImGui, "editor UI (ImGui)", "エディタ UI (ImGui)")
MYE_STR(Prof_PhasePresent, "present (incl. vsync wait)", "Present (vsync 待ちを含む)")
MYE_STR(Prof_PhaseOther, "other / unmeasured", "その他・未計測")
MYE_STR(Prof_RankingHeader, "Heaviest items", "重い項目")
MYE_STR(Prof_GraphGpuLine, "GPU (render, last view)", "GPU (Render 全体、最後のビュー)")
MYE_STR(Prof_GraphFrame, "frame %llu / tick %llu: %.2f ms", "フレーム %llu / tick %llu: %.2f ms")
MYE_STR(Prof_GraphClickHint, "click to pause on this frame", "クリックでこのフレームに停止")
MYE_STR(Prof_NoScopes, "No CPU scopes were recorded in this frame.", "このフレームに CPU スコープの記録はありません。")
MYE_STR(Prof_DroppedScopes, "%d scope records were dropped (limit reached).", "スコープの記録を %d 件捨てました (上限超過)。")
MYE_STR(Prof_SelfHelp, "Self = time not covered by child scopes.", "自身 = 子スコープに含まれない時間。")
MYE_STR(Prof_GpuPassTotal, "passes total", "パス合計")
MYE_STR(Prof_GpuFrame, "render (last view)", "Render 全体 (最後のビュー)")
MYE_STR(Prof_GpuLatency, "GPU times are a few frames late (query readback).", "GPU 時間は数フレーム遅れの値です (クエリの読み出し遅延)。")
MYE_STR(Prof_GpuNotRun, "not run in this frame (last measured value)", "このフレームは未実行 (前回の計測値)")
MYE_STR(Prof_View, "View###ProfView", "ビュー###ProfView")
MYE_STR(Prof_ViewAll, "all views", "全ビュー")
MYE_STR(Prof_ViewRuntime, "1: runtime", "1: ランタイム")
MYE_STR(Prof_ViewScene, "2: Scene view", "2: シーンビュー")
MYE_STR(Prof_ViewGame, "3: Game view", "3: ゲームビュー")
MYE_STR(Prof_SecDraw, "Draw", "描画")
MYE_STR(Prof_SecCull, "Culling", "カリング")
MYE_STR(Prof_SecShadow, "Shadow", "影")
MYE_STR(Prof_SecLod, "Mesh LOD", "メッシュ LOD")
MYE_STR(Prof_RowDrawCalls, "draw calls", "ドローコール")
MYE_STR(Prof_RowTriangles, "triangles", "三角形")
MYE_STR(Prof_RowCulledFrustum, "frustum", "視錐台")
MYE_STR(Prof_RowCulledDistance, "distance", "距離")
MYE_STR(Prof_RowCulledScreenSize, "screen size", "画面サイズ")
MYE_STR(Prof_RowCulledNonMesh, "non-mesh items", "メッシュ以外")
MYE_STR(Prof_RowOccluded, "occluded (2 frames late)", "隠れた物 (2 フレーム遅れ)")
MYE_STR(Prof_RowUnculledEmitters, "GPU emitters not decided", "判定できなかった GPU エミッタ")
MYE_STR(Prof_RowOcclusionPhase1, "occlusion phase 1 instances (GPU count)", "オクルージョン フェーズ1 のインスタンス (GPU の数)")
MYE_STR(Prof_RowOcclusionPhase2, "occlusion phase 2 instances (GPU count)", "オクルージョン フェーズ2 のインスタンス (GPU の数)")
MYE_STR(Prof_RowShadowDrawCalls, "shadow draw calls", "影のドローコール")
MYE_STR(Prof_RowShadowTriangles, "shadow triangles", "影の三角形")
MYE_STR(Prof_RowCascadeDraws, "CSM draws per cascade", "CSM カスケード別ドロー")
MYE_STR(Prof_RowAtlasTiles, "atlas tiles", "アトラスのタイル")
MYE_STR(Prof_RowAtlasDraws, "atlas draws", "アトラスのドロー")
MYE_STR(Prof_RowAtlasCulledDraws, "atlas culled draws", "アトラスで省いたドロー")
MYE_STR(Prof_RowAtlasCulledFaces, "atlas culled faces", "アトラスで省いた面")
MYE_STR(Prof_ColLod, "LOD", "LOD")
MYE_STR(Prof_ColObjects, "Objects", "個数")
MYE_STR(Prof_SysLive, "Live values (not taken from the paused frame).", "現在の値です (停止中のフレームの値ではありません)。")
MYE_STR(Prof_SecGeneral, "General", "全般")
MYE_STR(Prof_SecParticles, "Particles", "パーティクル")
MYE_STR(Prof_SecFroxel, "Froxel fog", "フロクセル")
MYE_STR(Prof_SecAcoustic, "Acoustic field", "音響の残光")
MYE_STR(Prof_SecAcousticAudio, "Acoustic audio", "音響 × オーディオ")
MYE_STR(Prof_SecRt, "Ray tracing", "レイトレーシング")
MYE_STR(Prof_RowRenderPath, "render path", "レンダーパス")
MYE_STR(Prof_RowEntities, "entities", "エンティティ")
MYE_STR(Prof_RowCpuAlive, "CPU particles alive", "CPU パーティクル 生存数")
MYE_STR(Prof_RowCpuUpdateMs, "CPU particles update ms", "CPU パーティクル 更新 ms")
MYE_STR(Prof_RowGpuAlive, "GPU particles alive", "GPU パーティクル 生存数")
MYE_STR(Prof_RowFroxelCells, "cells", "セル数")
MYE_STR(Prof_RowFroxelDensity, "density", "密度")
MYE_STR(Prof_RowFroxelAnisotropy, "anisotropy g", "異方性 g")
MYE_STR(Prof_RowFroxelJitter, "slice jitter", "スライスのジッタ")
MYE_STR(Prof_RowFroxelHistory, "history valid", "履歴が有効")
MYE_STR(Prof_RowAcousticUploadMs, "upload ms (CPU; 0 can mean skipped)", "転送 ms (CPU。0 は省略したフレームもある)")
MYE_STR(Prof_RowAcousticCells, "cells", "セル数")
MYE_STR(Prof_RowAcousticWaves, "active waves", "有効な波")
MYE_STR(Prof_RowAcousticSupplied, "supplied to lighting", "光パスへ供給")
MYE_STR(Prof_RowAaProbeMs, "probe ms", "プローブ ms")
MYE_STR(Prof_RowAaRebuilds, "rebuilds", "再構築回数")
MYE_STR(Prof_RowAaBoxCells, "box cells", "箱のセル数")
MYE_STR(Prof_RowAaShaped, "shaped sources", "整形した音源")
MYE_STR(Prof_RowAaOpenness, "openness", "開放度")
MYE_STR(Prof_RowAaShots, "shots", "ショット数")
MYE_STR(Prof_RowAaRoomT, "room t", "部屋 t")
MYE_STR(Prof_RowRtInstances, "BVH instances", "BVH インスタンス")
MYE_STR(Prof_RowRtTriangles, "BVH triangles", "BVH 三角形")
MYE_STR(Prof_RowRtBuildMs, "BVH build ms (CPU)", "BVH 構築 ms (CPU)")
MYE_STR(Prof_RowRtResolution, "resolution %", "解像度 %")
MYE_STR(Prof_RowRtBounces, "GI bounces", "GI バウンス数")
MYE_STR(Prof_RowMemLive, "live allocations", "生存中の確保")
MYE_STR(Prof_RowMemAllocs, "allocations (cumulative)", "確保回数 (累計)")
MYE_STR(Prof_RowMemFrees, "frees (cumulative)", "解放回数 (累計)")
MYE_STR(Prof_TabHistory, "Captures###ProfTabHistory", "記録###ProfTabHistory")
MYE_STR(Prof_CaptureEnable, "Capture frames slower than###ProfCapEnable", "これより遅いフレームを記録###ProfCapEnable")
MYE_STR(Prof_CaptureClear, "Clear###ProfCapClear", "消去###ProfCapClear")
MYE_STR(Prof_CaptureEmpty, "No frame has exceeded the threshold yet.", "しきい値を超えたフレームはまだありません。")
MYE_STR(Prof_CaptureHelp, "Select a row to inspect that frame in every tab (the history pauses).", "行を選ぶと、全タブがそのフレームの内容になります (履歴は停止します)。")
MYE_STR(Prof_ColFrame, "Frame", "フレーム")
MYE_STR(Prof_ColTick, "Tick", "Tick")
MYE_STR(Prof_ColFrameMs, "Frame ms", "フレーム ms")
MYE_STR(Prof_ColHeaviest, "Heaviest item", "最大の項目")
MYE_STR(Prof_ViewingCapture, "viewing capture: frame %llu (tick %llu)", "記録を表示中: フレーム %llu (tick %llu)")
MYE_STR(Prof_ColBudget, "Budget ms", "予算 ms")
MYE_STR(Prof_BudgetEdit, "Budget ms (0 = none)###ProfBudgetEdit", "予算 ms (0 = なし)###ProfBudgetEdit")
MYE_STR(Prof_BudgetHint, "Right-click a row to set its budget.", "行を右クリックすると予算を設定できます。")
MYE_STR(Prof_OverBudgetHeader, "Over budget", "予算超過")
MYE_STR(Prof_BudgetToast, "%s is over budget: %.2f ms (budget %.2f ms)", "%s が予算を超えています: %.2f ms (予算 %.2f ms)")
MYE_STR(Prof_ItemTiming, "Time each script / entity###ProfItemTiming", "スクリプト別・エンティティ別を計測###ProfItemTiming")
MYE_STR(Prof_ItemTimingHelp, "Reads the clock twice per script call and per entity step while this window is open.", "この窓を開いている間、スクリプトの呼び出しとエンティティの処理ごとに時計を 2 回読みます。")
MYE_STR(Prof_ItemsOff, "Turn the option above on to see which script or entity is heavy.", "上の項目を入れると、どのスクリプト・エンティティが重いかを表示します。")
MYE_STR(Prof_ItemsByName, "By script / system", "スクリプト・システム別")
MYE_STR(Prof_ItemsByEntity, "By entity (heaviest first)", "エンティティ別 (重い順)")
MYE_STR(Prof_ItemsDropped, "%d entity rows did not fit (the totals above are still exact).", "エンティティ別の行が %d 件あふれました (上の合計は正確です)。")
MYE_STR(Prof_ItemsNotCovered, "No per-entity rows for perception and particles (worker threads) or physics and navmesh crowds (stepped as a whole).", "知覚・パーティクル (ワーカースレッド) と、物理・ナビのクラウド (一括処理) にはエンティティ別の行がありません。")
MYE_STR(Prof_ItemsSelectHint, "Click a row to select the entity.", "行をクリックするとエンティティを選択します。")
MYE_STR(Prof_ColCategory, "Category", "分類")
MYE_STR(Prof_ColEntity, "Entity", "エンティティ")
MYE_STR(Prof_ColMs, "ms", "ms")
MYE_STR(Prof_EntityDead, "(destroyed)", "(破棄済み)")
MYE_STR(Prof_EntityUnnamed, "(unnamed)", "(名前なし)")
MYE_STR(Prof_TabMemory, "Memory###ProfTabMemory", "メモリ###ProfTabMemory")
MYE_STR(Prof_MemPerFrame, "Allocations per frame", "フレームあたりの確保")
MYE_STR(Prof_MemScopeNote, "Counts operator new in Editor.exe. GameLogic.dll has its own heap and is not included.", "Editor.exe 内の operator new を数えています。GameLogic.dll は別ヒープなので含みません。")
MYE_STR(Prof_MemTagGeneral, "other", "その他")
MYE_STR(Prof_MemTagAsset, "assets / hot reload", "アセット・ホットリロード")
MYE_STR(Prof_MemTagTick, "simulation", "シミュレーション")
MYE_STR(Prof_MemTagPhysics, "physics", "物理")
MYE_STR(Prof_MemTagScript, "scripts", "スクリプト")
MYE_STR(Prof_MemTagRender, "rendering", "描画")
MYE_STR(Prof_MemTagEditorUi, "editor UI", "エディタ UI")
MYE_STR(Prof_MemTagTotal, "total", "合計")
MYE_STR(Prof_ColAllocNow, "Allocs now", "確保 今回")
MYE_STR(Prof_ColAllocAvg, "Allocs avg", "確保 平均")
MYE_STR(Prof_ColAllocMax, "Allocs max", "確保 最大")
MYE_STR(Prof_ColBytesAvg, "Bytes avg", "バイト 平均")
MYE_STR(Prof_SecMemTotals, "Totals", "合計")
MYE_STR(Prof_RowMemLiveBytes, "live memory", "生存中のメモリ")
MYE_STR(Prof_RowMemTotalBytes, "allocated (cumulative)", "確保した合計 (累計)")
MYE_STR(Prof_SecGpuMemory, "GPU memory", "GPU メモリ")
MYE_STR(Prof_GpuMemNote, "Tracked = resources created through the tracked helpers (estimated from their descriptions). Passes that create buffers directly are not included.", "追跡済み = 追跡口を通して作ったリソース (desc からの見積もり)。パスが直接作ったバッファは含みません。")
MYE_STR(Prof_GpuKindTexture, "textures", "テクスチャ")
MYE_STR(Prof_GpuKindRenderTarget, "render targets", "レンダーターゲット")
MYE_STR(Prof_GpuKindBuffer, "buffers", "バッファ")
MYE_STR(Prof_GpuKindMesh, "meshes", "メッシュ")
MYE_STR(Prof_GpuKindVolume, "volume textures", "ボリュームテクスチャ")
MYE_STR(Prof_GpuMemTracked, "tracked total", "追跡済みの合計")
MYE_STR(Prof_GpuMemProcess, "process total (DXGI)", "プロセス全体 (DXGI)")
MYE_STR(Prof_GpuMemBudget, "budget (DXGI)", "予算 (DXGI)")
MYE_STR(Prof_GpuMemUntracked, "untracked (process - tracked)", "未追跡 (全体 - 追跡済み)")
MYE_STR(Prof_GpuMemLargest, "Largest resources", "大きいリソース")
MYE_STR(Prof_ColCount, "Count", "個数")
MYE_STR(Prof_ColSize, "Size", "サイズ")
MYE_STR(Prof_TabAssets, "Assets###ProfTabAssets", "アセット###ProfTabAssets")
MYE_STR(Prof_SecAssetQueues, "Pending", "待ち")
MYE_STR(Prof_RowAsyncTextures, "textures waiting for async load", "非同期ロード待ちのテクスチャ")
MYE_STR(Prof_RowAsyncShaders, "shaders being recompiled", "再コンパイル中のシェーダー")
MYE_STR(Prof_RowAssetTotal, "loads recorded since start", "起動からの読み込み件数")
MYE_STR(Prof_SecAssetLoads, "Recent loads", "最近の読み込み")
MYE_STR(Prof_AssetLoadsNote, "Loads shorter than 0.05 ms are not recorded. With Heaviest first off, the newest is at the top.", "0.05 ms 未満の読み込みは記録しません。「重い順」を外すと新しい順に並びます。")
MYE_STR(Prof_AssetLoadsEmpty, "No load has been recorded yet.", "読み込みの記録はまだありません。")
MYE_STR(Prof_ColAgo, "Seconds ago", "何秒前")
MYE_STR(Prof_TabJobs, "Jobs###ProfTabJobs", "ジョブ###ProfTabJobs")
MYE_STR(Prof_JobsOff, "The job system is off or has no workers: parallel ranges run on the calling thread.", "ジョブシステムが無効か、ワーカーがありません。並列レンジは呼び出しスレッドで直列に実行されます。")
MYE_STR(Prof_SecJobThreads, "Time per frame", "フレームあたりの時間")
MYE_STR(Prof_ColThread, "Thread", "スレッド")
MYE_STR(Prof_ColBusy, "Busy / frame", "稼働率")
MYE_STR(Prof_JobCallerBusy, "main thread (running chunks)", "メインスレッド (チャンクの実行)")
MYE_STR(Prof_JobCallerWait, "main thread (waiting for workers)", "メインスレッド (ワーカーの完了待ち)")
MYE_STR(Prof_JobWorker, "worker %d", "ワーカー %d")
MYE_STR(Prof_SecJobCounts, "Counts", "回数")
MYE_STR(Prof_RowJobWorkers, "workers", "ワーカー数")
MYE_STR(Prof_RowJobBatches, "parallel batches / frame (average)", "並列バッチ数/フレーム (平均)")
MYE_STR(Prof_RowJobChunks, "chunks run by workers / frame (average)", "ワーカーが処理したチャンク数/フレーム (平均)")
MYE_STR(Prof_JobsNote, "Only JobSystem ranges are counted. Texture decoding, shader recompiles, audio streaming and bake threads are separate threads.", "数えているのは JobSystem の並列レンジだけです。テクスチャのデコード・シェーダーの再コンパイル・音声ストリーム・焼き込みは別スレッドです。")
MYE_STR(Prof_TickFrameNote, "The shown frame ran no tick; CPU scopes are from frame %llu, the last one that did.", "表示中のフレームは tick が無いため、CPU スコープは直前に tick があったフレーム %llu の値です。")
MYE_STR(Prof_ItemsRefreshNote, "Table values and order refresh twice a second so rows do not jump around (the frame graph stays live).", "表の値と並びは、行が動き回らないよう 0.5 秒ごとに更新します (フレームグラフは毎フレーム動きます)。")
MYE_STR(Prof_Yes, "yes", "はい")
MYE_STR(Prof_No, "no", "いいえ")
MYE_STR(Prof_PerfHeader,      "Performance CI", "性能回帰 CI")
MYE_STR(Prof_PerfBaseSha,     "Baseline SHA (empty = first parent)###ProfPerfBase",
                              "基準 SHA (空欄なら第一親)###ProfPerfBase")
MYE_STR(Prof_PerfRun,         "Run Performance CI###ProfPerfRun", "性能回帰 CI を起動###ProfPerfRun")
MYE_STR(Prof_PerfRunning,     "Starting Performance CI...", "性能回帰 CI を起動中...")
MYE_STR(Prof_PerfWaiting,     "Waiting for the CI result artifact...", "CI の結果成果物を待っています...")
MYE_STR(Prof_PerfDownloading, "Retrying the result download...", "結果のダウンロードを再試行しています...")
MYE_STR(Prof_PerfComplete,    "Performance results loaded.", "性能計測の結果を読み込みました。")
MYE_STR(Prof_PerfFailed,      "Could not start Performance CI.", "性能回帰 CI を起動できませんでした。")
MYE_STR(Prof_PerfInvalidResult, "The performance result is missing or invalid.",
                              "性能計測の結果が見つからないか、形式が正しくありません。")
MYE_STR(Prof_PerfInvalidSha,  "Enter a 40-digit commit SHA.", "40 桁のコミット SHA を入力してください。")
MYE_STR(Prof_PerfNoRepo,      "The engine repository was not found.", "エンジンのリポジトリが見つかりません。")
MYE_STR(Prof_PerfCopyLink,    "Copy CI link###ProfPerfCopyLink", "CI リンクをコピー###ProfPerfCopyLink")
MYE_STR(Prof_PerfMetric,      "Metric", "項目")
MYE_STR(Prof_PerfCurrent,     "Current ms", "現在 ms")
MYE_STR(Prof_PerfBaseline,    "Baseline ms", "基準 ms")
MYE_STR(Prof_PerfChange,      "Change", "増減率")
MYE_STR(Prof_PerfGoal,        "Goal ratio", "目標比")
MYE_STR(Prof_PerfTargetCommit, "Measured commit", "計測したコミット")
MYE_STR(Prof_PerfBaseCommit,   "Baseline commit", "基準コミット")
MYE_STR(Perf_Refresh,         "Refresh Gitline###PerfRefresh", "Gitline を更新###PerfRefresh")
MYE_STR(Perf_HistoryError,    "Could not load the engine Git history.",
                               "エンジンの Git 履歴を読み込めませんでした。")
MYE_STR(Perf_FirstParent,     "Using the first parent of HEAD.", "HEAD の第一親を基準にします。")
MYE_STR(Perf_UseFirstParent,  "Use first parent###PerfFirstParent", "第一親を基準にする###PerfFirstParent")
MYE_STR(Perf_LaunchedTarget,  "Run target", "実行時の対象")
MYE_STR(Perf_LaunchedBase,    "Run baseline", "実行時の基準")

// ---- パーティクル設定 (M47b) ----
MYE_STR(Particle_Backend,     "Backend",                     "バックエンド")
MYE_STR(Particle_Cpu,         "CPU (SIMD)",                  "CPU (SIMD)")
MYE_STR(Particle_Gpu,         "GPU (Compute)",               "GPU (Compute)")
MYE_STR(Particle_Compare,     "Compare mode (side by side)", "比較モード (並べて表示)")
MYE_STR(Particle_Simd,        "CPU SIMD (SSE)",              "CPU SIMD (SSE)")
MYE_STR(Particle_Speedup,     "speedup: x%.1f",              "速度比: x%.1f")
MYE_STR(Particle_GpuOffset,   "GPU cloud is offset +%.1f on X",
                              "GPU 側は X に +%.1f ずらして描画しています")
MYE_STR(Particle_Alive,       "alive: %u",                   "生存数: %u")
MYE_STR(Particle_Update,      "update: %.3f ms",             "更新: %.3f ms")
MYE_STR(Particle_EditHint,    "(emitter properties are edited in the Inspector)",
                              "(エミッタの各種設定は Inspector で編集します)")
// M66h: この窓のトグルは共有ファイルを書かない (決定 8)。どこで永続化されるかを言う
MYE_STR(Particle_SessionOnly, "  this session only - the project default lives in Project Settings",
                              "  このセッションのみ — プロジェクト既定は「プロジェクト設定」にあります")

// ---- ビルド設定 (M47b) ----
MYE_STR(Build_Desc,           "Package Runtime.exe + GameLogic.dll + C# host + assets\\ into a folder.",
                              "Runtime.exe + GameLogic.dll + C# ホスト + assets\\ を 1 つのフォルダにまとめます。")
MYE_STR(Build_ReleaseNote,    "(Compile the Release config in Visual Studio / MSBuild first.)",
                              "(先に Visual Studio / MSBuild で Release 構成をビルドしてください。)")
MYE_STR(Build_BundleDotnet,   "Bundle .NET runtime (self-contained)",
                              ".NET ランタイムを同梱 (self-contained)")
MYE_STR(Build_BootScene,      "Boot scene",     "起動シーン")
MYE_STR(Build_OutputFolder,   "Output folder",  "出力フォルダ")
MYE_STR(Build_Package,        "Package Build",  "ビルドを作成")
MYE_STR(Build_OpenFolder,     "Open Folder",    "フォルダを開く")
// ---- ビルド段階化 (M51j) ----
MYE_STR(Build_OptScripts,     "Rebuild scripts first (C++ / C#)",
                              "先にスクリプトを再ビルド (C++ / C#)")
MYE_STR(Build_OptDds,         "Cook textures to DDS in the package",
                              "パッケージ内のテクスチャを DDS にクック")
MYE_STR(Build_OptZip,         "Zip the output folder",
                              "出力フォルダを zip 圧縮")
MYE_STR(Build_StScripts,      "1) Script rebuild",      "1) スクリプト再ビルド")
MYE_STR(Build_StCs,           "2) C# compile",          "2) C# コンパイル")
MYE_STR(Build_StCook,         "3) Asset cook warm-up",  "3) アセットクック温め")
MYE_STR(Build_StCopy,         "4) Package copy",        "4) パッケージコピー")
MYE_STR(Build_StDds,          "5) DDS texture cook",    "5) DDS テクスチャクック")
MYE_STR(Build_StZip,          "6) Zip archive",         "6) zip 圧縮")
MYE_STR(Build_Skipped,        "(skipped)",              "(スキップ)")
MYE_STR(Build_Working,        "Working:",               "実行中:")
MYE_STR(Build_DoneOk,         "Build finished.",        "ビルドが完了しました。")
MYE_STR(Build_Failed,         "Build failed - see the stage list / Console.",
                              "ビルドに失敗しました — 段の一覧とコンソールを確認してください。")

// ---- プロジェクト設定 (M47b) ----
MYE_STR(PrjSet_Rendering,     "Rendering",           "レンダリング")
MYE_STR(PrjSet_ActivePath,    "Active render path: %s", "現在のレンダーパス: %s")
MYE_STR(PrjSet_RenderPathNote, "  Applied at once and written to assets/project_settings.json; the editor and runtime start with it. Screenshot runs always use Forward (use --deferred).",
                              "  即座に反映し、assets/project_settings.json に書き込みます。エディタと Runtime は次回もこのパスで起動します。スクショ撮影の実行は常に Forward です (--deferred で指定)。")
MYE_STR(PrjSet_Editor,        "Editor",              "エディタ")
MYE_STR(PrjSet_ExternalCmd,   "External editor cmd", "外部エディタのコマンド")
MYE_STR(PrjSet_SnapTranslate, "Snap: translate",     "スナップ: 移動")
MYE_STR(PrjSet_SnapRotate,    "Snap: rotate (deg)",  "スナップ: 回転 (度)")
MYE_STR(PrjSet_SnapScale,     "Snap: scale",         "スナップ: 拡縮")
MYE_STR(PrjSet_GridVisible,   "Grid visible",        "グリッドを表示")
MYE_STR(PrjSet_SaveSettings,  "Save Settings",       "設定を保存")
// ---- パーティクルのプロジェクト既定 (M66h、決定 8) ----
// ★ここが particleBackend を assets\project_settings.json へ書き戻す**唯一の**場所。
//   比較モード / SIMD は個人設定なのでこの窓には出さない (Particle Settings 窓 + .mye\)
MYE_STR(PrjSet_ParticleBackend, "Particle backend", "パーティクルバックエンド")
MYE_STR(PrjSet_SaveParticles, "Set as project default###PrjSetSaveParticles",
                              "プロジェクト既定にする###PrjSetSaveParticles")
MYE_STR(PrjSet_ParticleNote,  "  written to assets/project_settings.json (shared). Compare mode and SIMD are personal settings.",
                              "  assets/project_settings.json (共有) に書き込みます。比較モードと SIMD は個人設定です。")
MYE_STR(PrjSet_ParticleSaved, "Particle backend saved as the project default.",
                              "パーティクルバックエンドをプロジェクト既定として保存しました。")
// M99: Project Settings > Rendering のカリング
MYE_STR(PrjSet_Culling,       "Culling",           "カリング")
MYE_STR(PrjSet_CullNote,      "  Applied to the running editor at once and written to assets/project_settings.json. The runtime reads it at launch.",
                              "  実行中のエディタへ即座に反映し、assets/project_settings.json に書き込みます。Runtime は起動時に読みます。")
MYE_STR(PrjSet_CullMinScreenSize, "Minimum screen size###PrjSetCullMinSize", "最小画面サイズ###PrjSetCullMinSize")
MYE_STR(PrjSet_CullMinScreenSizeHint, "Bounding sphere height as a fraction of the screen height (0 < x <= 1). Objects below it are dropped when screen size culling is on",
                              "外接球の画面高さに対する比 (0 < x <= 1)。画面サイズカリングが ON のとき、これより小さい物を落とします")
MYE_STR(PrjSet_CullMaxDistance, "Default max draw distance (m)###PrjSetCullMaxDist", "既定の最大描画距離 (m)###PrjSetCullMaxDist")
MYE_STR(PrjSet_CullMaxDistanceHint, "0 = unlimited. Per-tag and per-object distances take the smallest value above 0",
                              "0 = 無制限。タグ別・物ごとの距離とは、0 より大きい最小の値が使われます")
MYE_STR(PrjSet_CullTagDistances, "Max draw distance per tag (m, 0 = none)", "タグ別の最大描画距離 (m、0 = 設定なし)")
MYE_STR(PrjSet_UI,            "UI###PrjSetUI",       "UI###PrjSetUI")
MYE_STR(PrjSet_UIHint,        "Reference resolution of the default canvas (UI without a Canvas, and Canvases whose reference is 0). Saved to assets/project_settings.json (shared) and applied on the next launch.",
                              "既定キャンバス (Canvas の無い UI と、基準解像度 0 の Canvas) の基準解像度。assets/project_settings.json (共有) に保存し、次回起動から反映されます。")
MYE_STR(PrjSet_UIReference,   "Reference resolution###PrjSetUIRef", "基準解像度###PrjSetUIRef")
MYE_STR(PrjSet_UIActive,      "In effect now: %d x %d", "現在の実効値: %d x %d")
MYE_STR(PrjSet_SaveUI,        "Save UI settings###PrjSetSaveUI", "UI 設定を保存###PrjSetSaveUI")
MYE_STR(PrjSet_UISaved,       "Saved. The new reference resolution applies after a restart.",
                              "保存しました。新しい基準解像度は再起動後に反映されます。")
// ---- Compute (M91h)。kernelOverrides だけここから project_settings.json へ書き戻す ----
MYE_STR(PrjSet_Compute,       "Compute###PrjSetCompute",    "Compute (計算)###PrjSetCompute")
MYE_STR(PrjSet_ComputeHint,   "Execution limits come from the \"compute\" section of assets/project_settings.json (read at launch, shared). Only the per-kernel CPU-only overrides below can be saved here.",
                              "実行の負荷枠は assets/project_settings.json の \"compute\" 節 (共有、起動時に読み込み) にあります。下のカーネル単位の CPU 固定だけ、ここから保存できます。")
MYE_STR(PrjSet_ComputeNoOverrides, "(no kernel is fixed to CPU)", "(CPU 固定にしているカーネルはありません)")
MYE_STR(PrjSet_SaveCompute,   "Save overrides as the project default###PrjSetSaveCompute",
                              "上書きをプロジェクト既定として保存###PrjSetSaveCompute")
MYE_STR(PrjSet_ComputeSaved,  "Kernel overrides saved to assets/project_settings.json.",
                              "カーネルの上書きを assets/project_settings.json に保存しました。")
// M75d: フォント計測表。cook の結果は次回起動から (sim が読む値なので実行中は差し替えない)
MYE_STR(PrjSet_FontMetrics,   "Font metrics",        "フォント計測表")
MYE_STR(PrjSet_FontMetricsHint, "Layout groups and content size fitters measure text inside the simulation with this table (per-glyph advances of the project font). Cook it again and commit it whenever you replace the font. Applied on the next launch.",
                              "Layout Group と Content Size Fitter は sim の中でこの表 (プロジェクトフォントの文字ごとの送り幅) を使ってテキストを測ります。フォントを差し替えたら作り直してコミットしてください。次回起動から反映されます。")
MYE_STR(PrjSet_FontMetricsActive, "In effect now: %s (%u glyphs)", "現在の実効値: %s (%u 文字)")
MYE_STR(PrjSet_FontMetricsNone, "In effect now: none - fixed metrics (0.8 line per glyph)",
                              "現在の実効値: なし - 固定メトリクス (1 文字 0.8 行)")
MYE_STR(PrjSet_FontMetricsSource, "Font: %s",        "対象フォント: %s")
MYE_STR(PrjSet_FontMetricsNoFont, "No .ttf / .ttc in assets/fonts - text is drawn with a system font and measured with fixed metrics.",
                              "assets/fonts に .ttf / .ttc がありません - 文字はシステムフォントで描かれ、固定メトリクスで測られます。")
MYE_STR(PrjSet_CookFontMetrics, "Cook font metrics###PrjSetCookFontMetrics", "計測表を作成###PrjSetCookFontMetrics")
MYE_STR(PrjSet_FontMetricsCooked, "Wrote %s (%u glyphs). Commit it - it applies after a restart.",
                              "%s を書きました (%u 文字)。コミットしてください - 再起動後に反映されます。")
MYE_STR(PrjSet_FontMetricsUnchanged, "%s is already up to date (%u glyphs).",
                              "%s は最新です (%u 文字)。")
MYE_STR(PrjSet_FontMetricsFailed, "Could not cook font metrics: %s", "計測表を作成できませんでした: %s")
MYE_STR(PrjSet_PhysicsLayers, "Physics Layers",      "物理レイヤー")
MYE_STR(PrjSet_SaveLayers,    "Save Layers",         "レイヤーを保存")
MYE_STR(PrjSet_NavAreas,      "NavMesh Areas",       "ナビメッシュのエリア") // M82g
MYE_STR(PrjSet_SaveNavAreas,  "Save Areas",          "エリアを保存")
MYE_STR(PrjSet_NavAreaHint,   "Display names only (the sim uses area numbers). 0 to 2 are fixed.",
                              "表示名のみ (sim はエリア番号を使う)。0〜2 は固定名")
MYE_STR(PrjSet_NavAgentTypes, "NavMesh Agent Types", "ナビメッシュのエージェント種別") // M84a
MYE_STR(PrjSet_NavAgentHint,  "A NavMeshSurface copies these sizes when you pick its type and when you bake. Id 0 cannot be removed.",
                              "NavMeshSurface は種別を選んだときと Bake のときにこの寸法を写します。id 0 は消せません")
MYE_STR(PrjSet_ColAgentName,  "Name###agentName",    "名前###agentName")
MYE_STR(PrjSet_ColAgentRadius, "Radius###agentRadius", "半径###agentRadius")
MYE_STR(PrjSet_ColAgentHeight, "Height###agentHeight", "高さ###agentHeight")
MYE_STR(PrjSet_ColAgentClimb, "Max Climb###agentClimb", "登れる段差###agentClimb")
MYE_STR(PrjSet_ColAgentSlope, "Max Slope###agentSlope", "登れる傾斜###agentSlope")
MYE_STR(PrjSet_ColAgentDrop,  "Drop Height###agentDrop", "飛び降りの高さ###agentDrop")
MYE_STR(PrjSet_ColAgentJump,  "Jump Distance###agentJump", "飛び越えの距離###agentJump")
MYE_STR(PrjSet_AddNavAgent,   "Add Agent Type",      "種別を追加")
MYE_STR(PrjSet_RemoveNavAgent, "Remove###removeAgent", "削除###removeAgent")
MYE_STR(PrjSet_SaveNavAgents, "Save Agent Types",    "エージェント種別を保存")
MYE_STR(PrjSet_SortingLayers, "Sorting Layers",      "ソート層") // M94
MYE_STR(PrjSet_SortingHint,   "Sprites draw from the top row to the bottom row. The id (0..31) is what sprites store, so renaming or reordering keeps them. Default cannot be removed.",
                              "スプライトは上の行から順に描かれます。スプライトが持つのは id (0..31) なので、改名や並べ替えをしても保たれます。Default は消せません")
MYE_STR(PrjSet_AddSortingLayer, "Add Layer",         "層を追加")
MYE_STR(PrjSet_RemoveSortingLayer, "Remove###removeSortLayer", "削除###removeSortLayer")
MYE_STR(PrjSet_SortingLayerUp, "Up###sortLayerUp",   "上へ###sortLayerUp")
MYE_STR(PrjSet_SortingLayerDown, "Down###sortLayerDown", "下へ###sortLayerDown")
MYE_STR(PrjSet_SaveSortingLayers, "Save Sorting Layers", "ソート層を保存")
MYE_STR(PrjSet_Shortcuts,     "Shortcuts",           "ショートカット")
MYE_STR(PrjSet_ColAction,     "Action###action",     "操作###action")
MYE_STR(PrjSet_ColKey,        "Key###key",           "キー###key")
MYE_STR(PrjSet_CmdHint,       "  {vs} = open in Visual Studio with the project solution. Otherwise {file} / {line} are substituted",
                              "  {vs} = プロジェクトのソリューションごと Visual Studio で開く。それ以外は {file} / {line} を置換して実行")
MYE_STR(PrjSet_LayerHint,     "Display names only (the sim uses layer numbers). Applies to Collider layer/mask",
                              "表示名のみ (sim はレイヤー番号を使う)。Collider の layer/mask に反映")
// ---- 部位タグ (M48f) ----
MYE_STR(PrjSet_PartTags,      "Part Tags",           "部位タグ")
MYE_STR(PrjSet_SavePartTags,  "Save Part Tags",      "部位タグを保存")
MYE_STR(PrjSet_AddPartTag,    "Add Tag",             "タグを追加")
MYE_STR(PrjSet_PartTagHint,   "The tag ID is the hash of its NAME — renaming a tag breaks scenes that already use it "
                              "(unlike physics layers, where the number is the identity)",
                              "タグ ID は**名前のハッシュ**です — 名前を変えると、既にそのタグを使っているシーンの参照が切れます "
                              "(番号が実体の物理レイヤーとは性質が違います)")
// ---- 汎用タグ (TagComponent) ----
MYE_STR(PrjSet_Tags,          "Tags",                "タグ")
MYE_STR(PrjSet_SaveTags,      "Save Tags",           "タグを保存")
MYE_STR(PrjSet_MoreTags,      "More Rows",           "行を増やす")
MYE_STR(PrjSet_TagHint,       "A tag is a number 0-63; the name is only a label, so renaming keeps scenes intact. "
                              "Scripts look names up with TagIndex.",
                              "タグの実体は番号 0〜63 で、名前はラベルです (名前を変えてもシーンの参照は切れません)。"
                              "スクリプトは TagIndex で名前から番号を引きます。")
// ---- 入力アクション (M51d) ----
MYE_STR(PrjSet_Input,         "Input Actions",       "入力アクション")
MYE_STR(PrjSet_InputHint,     "Action map (assets/input/actions.json). Evaluated every tick; Save applies immediately. "
                              "Click a binding to remove it; right-click +/- keys to clear",
                              "アクションマップ (assets/input/actions.json)。毎 tick 評価。保存で即反映。"
                              "割り当てはクリックで削除、+/- キーは右クリックで解除")
MYE_STR(PrjSet_Actions,       "Actions",             "アクション")
MYE_STR(PrjSet_Axes,          "Axes",                "軸")
MYE_STR(PrjSet_AddAction,     "Add Action",          "アクションを追加")
MYE_STR(PrjSet_AddAxis,       "Add Axis",            "軸を追加")
MYE_STR(PrjSet_AddKey,        "+ Key",               "+ キー")
MYE_STR(PrjSet_AddPad,        "+ Pad",               "+ パッド")
MYE_STR(PrjSet_AddMouse,      "+ Mouse",             "+ マウス")
MYE_STR(PrjSet_CaptureWait,   "Press a key... (Esc to cancel)", "キー入力待ち... (Esc で取消)")
MYE_STR(PrjSet_SaveInput,     "Save Input",          "入力設定を保存")
MYE_STR(PrjSet_Deadzone,      "Deadzone",            "デッドゾーン")
MYE_STR(PrjSet_BufferTicks,   "Buffer",              "先行受付")
MYE_STR(PrjSet_BufferTicksTip, "Input buffer window in ticks. A press stays usable (B) for this many ticks until a script consumes it. 0 = off. Only the first 32 actions can buffer.",
                              "先行入力の受付時間 (tick)。押してからこの tick 数のあいだ、スクリプトが消費するまで使える (B)。0 = なし。先頭 32 本のアクションだけが持てる。")
MYE_STR(PrjSet_AxisResponse,  "Stick response",      "スティックの応答")
MYE_STR(PrjSet_OuterDeadzone, "Outer deadzone",      "外側の遮断")
MYE_STR(PrjSet_LiveLegend,    "Live: H=held P=pressed R=released", "ライブ: H=押下中 P=押した瞬間 R=離した瞬間")
MYE_STR(PrjSet_PadAxis,       "Pad axis",            "パッド軸")
MYE_STR(Build_TipBundle,      "ON: bundles the .NET 8 runtime under dotnet\\ so the target machine does not need .NET\n"
                              "OFF: the target machine must have the .NET 8 runtime installed",
                              "ON: .NET 8 ランタイムを dotnet\\ に同梱し、配布先に .NET 不要にする\n"
                              "OFF: 配布先に .NET 8 ランタイムのインストールが必要")
MYE_STR(Build_TipDds,         "Converts .png/.jpg/.tga inside the package to .dds (per-texture .meta settings apply)\n"
                              "and removes the source images. The runtime falls back to the .dds automatically.\n"
                              "BC compression is lossy - set compress=none in Import Settings for LUTs etc.",
                              "パッケージ内の .png/.jpg/.tga を .dds へ変換し (各テクスチャの .meta 設定を適用)、元画像を除去します。\n"
                              "ランタイムは元画像が無ければ自動で同名 .dds を読みます。\n"
                              "BC 圧縮は非可逆 — LUT 等はインポート設定で「圧縮なし」にしてください。")

// ---- シーンビューのツールバー (M47b) ----
MYE_STR(SceneView_Move,       "Move",       "移動")
MYE_STR(SceneView_Rotate,     "Rotate",     "回転")
MYE_STR(SceneView_Scale,      "Scale",      "拡縮")
MYE_STR(SceneView_Ortho,      "Ortho",      "平行投影")
MYE_STR(SceneView_Mode2D,     "2D",         "2D")
MYE_STR(SceneView_Mode2DTip,  "2D mode: orthographic XY front view. Wheel = zoom, middle/right drag = pan, F = frame selection.",
                              "2D モード: 正射影の XY 正面ビュー。ホイール = ズーム、中/右ドラッグ = パン、F = 選択へ寄る。")
MYE_STR(SceneView_Grid,       "Grid",       "グリッド")
MYE_STR(SceneView_Gizmos,     "Gizmos",     "ギズモ")
MYE_STR(SceneView_Ghosts,     "Ghosts",     "ゴースト")
MYE_STR(SceneView_Ui,         "UI",         "UI")
MYE_STR(SceneView_UiTip,      "Shows the in-game UI as a board in the XY plane (bottom-left = world origin, 1 canvas unit = 1 world unit). The board's aspect follows the Game view.",
                              "ゲーム内 UI を XY 平面の板として表示します (左下 = ワールド原点、1 キャンバス単位 = 1 ワールド単位)。板の縦横比は Game ビューに合わせます。")
MYE_STR(SceneView_UiNav,      "Nav",        "ナビ")
MYE_STR(SceneView_UiNavTip,   "Draws arrows on the UI board showing where each arrow key moves the focus (the same answer the game gives).",
                              "UI 板の上に、上下左右キーでフォーカスが移る先を矢印で描きます (ゲームの実際の移り先と同じ答え)。")
MYE_STR(SceneView_UiRectDriven,"Driven by the layout",  "レイアウトが決めています")
MYE_STR(SceneView_Lit,        "Lit",        "陰影あり")
MYE_STR(SceneView_Unlit,      "Unlit",      "陰影なし")
MYE_STR(SceneView_Wire,       "Wire",       "ワイヤー")
MYE_STR(SceneView_CamSpeed,   "cam %.1f",   "カメラ %.1f")
// ---- 物理デバッグ可視化 (M59e)。ボタン + ポップアップの 3 トグル ----
// 出力は debugLines なので SceneView だけでなく GameView にも出る
MYE_STR(SceneView_PhysDebug,  "Physics###sv_physdbg_btn", "物理###sv_physdbg_btn")
MYE_STR(SceneView_PhysContact, "Contact points###sv_phys_contacts",
                              "接触点と法線###sv_phys_contacts")
MYE_STR(SceneView_PhysImpulse, "Impulse strength###sv_phys_impulse",
                              "衝突の強さ###sv_phys_impulse")
MYE_STR(SceneView_PhysVel,    "Velocities###sv_phys_vel", "速度ベクトル###sv_phys_vel")
// M60a: 関節のアンカー 2 点 + ずれの線 + 軸
MYE_STR(SceneView_PhysJoint,  "Joint anchors###sv_phys_joint",
                              "関節のアンカー###sv_phys_joint")
// M60'c: 変形体 (ロープ等) の拘束線 + ピン
MYE_STR(SceneView_PhysDeform, "Deformables###sv_phys_deform",
                              "変形体###sv_phys_deform")
// ---- 音響デバッグ可視化 (M65b)。物理と同じ「ボタン + ポップアップ」の型 ----
// ★波が壁を貫通せず角を曲がったことを、ライティングの残光とは独立に目で確かめる手段
MYE_STR(SceneView_AcDebug,    "Acoustic###sv_acdbg_btn", "音響###sv_acdbg_btn")
MYE_STR(SceneView_AcFrontier, "Wavefront###sv_ac_frontier",
                              "波面###sv_ac_frontier")
MYE_STR(SceneView_AcOccupancy, "Occupancy###sv_ac_occupancy",
                              "占有セル###sv_ac_occupancy")
MYE_STR(SceneView_AcOrigin,   "Sound sources###sv_ac_origin",
                              "音源###sv_ac_origin")
MYE_STR(SceneView_AcListener, "Listeners###sv_ac_listener",
                              "聴者###sv_ac_listener")
// M65h: ボリューム境界。「高さが壁より 0.5m 高いだけで波が壁を飛び越える」罠 (M65b
// 申し送り 1) を目視で防ぐための箱ワイヤ
MYE_STR(SceneView_AcBounds,   "Volume bounds###sv_ac_bounds",
                              "ボリューム境界###sv_ac_bounds")
// ---- 関節の種類 (M60b)。Inspector の type コンボの選択肢 ----
// 表示順 = JointComponent.type の値順 (0..4)。値の意味を変えると既存シーンが壊れる
MYE_STR(Insp_JointBall,       "Ball (3 linear)",        "ボール (線形 3)")
MYE_STR(Insp_JointHinge,      "Hinge (spins on axis)",  "ヒンジ (軸まわりに回る)")
MYE_STR(Insp_JointFixed,      "Fixed (welded)",         "固定 (溶接)")
MYE_STR(Insp_JointSlider,     "Slider (glides on axis)", "スライダ (軸上を滑る)")
MYE_STR(Insp_JointCone,       "Cone (swing / twist)",   "コーン (スイング / ツイスト)")
// ---- キャラクター入力操作の移動方式 (M97a)。Inspector の mode コンボの選択肢 ----
// 表示順 = CharacterInputComponent.mode の値順 (charinputmode:: の 0..2)。値の意味を変えると既存シーンが壊れる
MYE_STR(Insp_CharInputWorldAxes3D,      "World Axes 3D",      "3D ワールド軸")
MYE_STR(Insp_CharInputCameraRelative3D, "Camera Relative 3D", "3D カメラ相対")
MYE_STR(Insp_CharInputSideScroll2D,     "Side Scroll 2D",     "2D 横スクロール")
// ---- カメラの視錐台ワイヤ / 操縦モード / プレビュー窓 ----
// 視錐台は選択中のカメラだけに出る。far は既定 1000 で素直に描くと画面を埋めるので、
// 「表示上の打ち切り距離」をここで可変にする (実 farZ の方が小さければそちらが勝つ)
MYE_STR(SceneView_FrustumFar, "frustum %.0fm", "視錐台 %.0fm")
MYE_STR(SceneView_PilotOn,    "Piloting: %s",  "操縦中: %s")
MYE_STR(SceneView_PilotStop,  "Stop###sv_pilot_stop", "停止###sv_pilot_stop")
MYE_STR(SceneView_PilotKeys,  "RMB look + WASDQE / wheel dolly / MMB pan move this camera."
                              "  Esc stops, F reframes the view.",
                              "右ドラッグで向き + WASDQE / ホイールで前後 / 中ドラッグで平行移動。"
                              "Esc で停止、F で視点を戻します。")
MYE_STR(SceneView_CamPreview, "Camera Preview", "カメラプレビュー")

// ---- インスペクター (M47b) ----
// フィールド名 (position / roughness など) の表示名はリフレクション由来 (MYE_JP) なのでここには無い。
// ここはインスペクターが自前で書いているラベルだけ
MYE_STR(Insp_NoSelection,     "(no selection)",             "(選択なし)")
MYE_STR(Insp_AddComponent,    "Add Component",              "コンポーネントを追加")
MYE_STR(Insp_CopyComponent,   "Copy Component",             "コンポーネントをコピー")
MYE_STR(Insp_PasteValues,     "Paste Component Values",     "コンポーネントの値を貼り付け")
MYE_STR(Insp_ResetComponent,  "Reset Component",            "コンポーネントをリセット")
MYE_STR(Insp_RemoveComponent, "Remove Component",           "コンポーネントを削除")
MYE_STR(Insp_ApplyToPrefab,   "Apply to Prefab",            "プレハブに適用")
MYE_STR(Insp_RevertToPrefab,  "Revert to Prefab",           "プレハブに戻す")
MYE_STR(Insp_AddToFeelMonitor, "Add to Feel Monitor",       "手触りモニタに追加")
MYE_STR(Insp_OpenFieldSource, "Click to open this variable in the code", "クリックでこの変数のコードを開く")
MYE_STR(Insp_FieldSourceMissing, "Declaration not found in the script sources:",
        "スクリプトのソースに宣言が見つかりません:")
MYE_STR(Insp_ApplyAll,        "Apply All",                  "すべて適用")
MYE_STR(Insp_RevertAll,       "Revert All",                 "すべて戻す")
// 構造上書き = コンポーネント追加/削除の Revert (M50c)
MYE_STR(Insp_RevertAddedComp, "Revert Added Component",     "追加したコンポーネントを戻す")
MYE_STR(Insp_RemovedComps,    "Removed prefab components:", "削除されたプレハブコンポーネント:")
MYE_STR(Insp_RestoreComp,     "Restore",                    "復元")
// 未知のコンポーネント (M70a)。型が引けないので編集はできないが、**保持していることを
// 見せないとユーザーは「消えた」と思って作り直す** = 型が戻った瞬間に二重になる
MYE_STR(Insp_UnknownComps,    "Unknown components (%d):",   "未知のコンポーネント (%d 個):")
MYE_STR(Insp_UnknownCompsHint, "The type is not registered - the values are kept as-is and "
                               "written back on save.",
                               "型が登録されていません。値はそのまま保持され、保存時に書き戻されます。")
// Collider の衝突マスク。"###" で ID を分ける
MYE_STR(Insp_Everything,      "Everything###mask_all",      "すべて###mask_all")
MYE_STR(Insp_Nothing,         "Nothing###mask_none",        "なし###mask_none")
MYE_STR(Insp_MaskMixed,       "Mixed (0x%08X)###mask_mixed", "一部 (0x%08X)###mask_mixed")
// 汎用タグ (名前欄の直下のタグ欄。M76k)
MYE_STR(Insp_TagLabel,        "Tag",                        "タグ")
MYE_STR(Insp_TagNone,         "None###tag_none",            "なし###tag_none")
MYE_STR(Insp_TagCount,        "%d tag(s)###tag_count",      "%d 個###tag_count")
MYE_STR(Insp_TagMore,         "+%d",                        "+%d")
MYE_STR(Insp_TagAdd,          "Add Tag...###tag_add",       "タグを追加...###tag_add")
MYE_STR(Insp_TagAddApply,     "Add###tag_add_ok",           "追加###tag_add_ok")
MYE_STR(Insp_TagAddFull,      "All 64 tag numbers are in use",
                              "64 個のタグ番号をすべて使用中です")
MYE_STR(Insp_TagHint,         "Unnamed numbers are hidden. Name tags in Project Settings > Tags",
                              "名前の無い番号は出しません。タグ名はプロジェクト設定 > タグで付けます")
// サイズの比率固定チェック (ツールチップ)
MYE_STR(Insp_ScaleLink,       "Constrain proportions",      "比率を固定")
// カメラ操縦モードの入口 (Camera コンポーネント固有のボタン)
// ★ラベルは切り替わるが ID は別々にしてある — 規則 10-b が "###" 右辺の一意を要求する
//   (Button は状態を持たないので ID が入れ替わっても実害は無い)
MYE_STR(Insp_PilotCamera,     "Pilot###insp_pilot_go",      "このカメラを操縦###insp_pilot_go")
MYE_STR(Insp_PilotStop,       "Stop###insp_pilot_stop",     "操縦を停止###insp_pilot_stop")
MYE_STR(Insp_PilotHint,       "(scene view camera controls move this camera)",
                              "(シーンビューのカメラ操作でこのカメラが動きます)")
MYE_STR(Insp_WaterPreviewStart, "Preview Waves###insp_water_preview_go",
                                "水面プレビュー###insp_water_preview_go")
MYE_STR(Insp_WaterPreviewStop,  "Stop Preview###insp_water_preview_stop",
                                "プレビュー停止###insp_water_preview_stop")
MYE_STR(Insp_WaterPreviewHint,  "(waves follow simulation ticks; this animates them while editing only)",
                                "(波の時計はシミュレーション tick。編集中だけ見た目を動かします)")
// ミニシーン編集モード (M48k)
MYE_STR(Tool_TipExitActorEdit, "Back to the scene",   "シーンへ戻る")
MYE_STR(Tool_TipSaveActor,    "Save this asset",      "このアセットを保存")
MYE_STR(Asset_InstantiateItem, "Place in Scene",      "シーンに配置")
// 部位 (ソケット) の特殊フィールド (M48i)。tag は名前ハッシュ、joint はモデルのジョイント名
MYE_STR(Insp_PartTagNone,     "(none)",                     "(なし)")
MYE_STR(Insp_PartTagUnknown,  "(unregistered 0x%016llX)",   "(未登録 0x%016llX)")
MYE_STR(Insp_PartTagHint,     "Part tags are name hashes — renaming a tag in Project Settings "
                              "breaks scenes that already use it",
                              "部位タグは名前のハッシュです — プロジェクト設定でタグ名を変えると、"
                              "既にそのタグを使っているシーンの参照が切れます")
MYE_STR(Insp_PartJointStatic, "(static socket)",            "(静的ソケット)")
MYE_STR(Insp_PartJointMissing, "%s (not in the model)",     "%s (モデルに無い)")
MYE_STR(Insp_PartNoSkin,      "no skinned mesh source — put the part under a skinned mesh or set "
                              "'source' (typed joint names are kept)",
                              "スキンメッシュの供給元がありません — 部位をスキンメッシュの下に置くか "
                              "'骨の供給元' を指定してください (入力したジョイント名はそのまま保持されます)")
MYE_STR(Insp_PartNotChild,    "a bone-following part must be a direct child of its skinned mesh",
                              "ボーン追従の部位は、スキンメッシュの直子である必要があります")
MYE_STR(Insp_BoundsNoPart,    "no Part component — RaycastParts ignores bounds without one",
                              "部位コンポーネントがありません — 範囲だけでは RaycastParts の対象になりません")
// マテリアルインスペクタのスライダ (リフレクション由来ではなく手書きラベル)
MYE_STR(Mat_Emissive,         "emissive",                   "自己発光")
MYE_STR(Mat_Metallic,         "metallic",                   "メタリック")
MYE_STR(Mat_Roughness,        "roughness",                  "ラフネス")
// M67: 反射クラス (Combo のラベルと 5 項目)
MYE_STR(Mat_ReflClass,        "reflection class",           "反射クラス")
MYE_STR(ReflClass_Hero,       "Hero",                       "主役")
MYE_STR(ReflClass_Character,  "Character",                  "キャラクター")
MYE_STR(ReflClass_Vehicle,    "Vehicle",                    "乗り物")
MYE_STR(ReflClass_Prop,       "Prop",                       "小物")
MYE_STR(ReflClass_Default,    "Default",                    "既定")
MYE_STR(Mat_ShadingModel,     "shading model",              "シェーディングモデル")
MYE_STR(ShadingModel_DefaultLit, "Default Lit",             "標準 (GGX)")
MYE_STR(ShadingModel_Subsurface, "Subsurface",              "サブサーフェス")
MYE_STR(ShadingModel_ClearCoat,  "Clear Coat",              "クリアコート")
MYE_STR(ShadingModel_Unlit,      "Unlit",                   "ライティングなし")
MYE_STR(ShadingModel_Cloth,      "Cloth (forward only)",    "布 (Forward 専用)")
MYE_STR(Insp_NoPublicFields,  "(no public fields)",         "(public なフィールドがありません)")
MYE_STR(Insp_NoManagedInst,   "(no managed instance — click 'Compile C# Scripts')",
                              "(マネージドインスタンスがありません — 「C# スクリプトをコンパイル」を押してください)")
// ---- スクリプトのインスペクターの Compute 欄 (M91h、Compute.ForEach) ----
MYE_STR(Insp_Compute,         "Compute###InspCompute",      "Compute (計算)###InspCompute")
MYE_STR(Insp_ComputeNone,     "(no kernels declared or used)", "(宣言・使用しているカーネルはありません)")
MYE_STR(Insp_ComputeOverrideNote, "Auto / CPU only is per kernel: it applies to every script that uses the kernel. It is kept for this session; save it in Project Settings > Compute.",
                              "Auto / CPU 固定はカーネル単位で、そのカーネルを使うすべてのスクリプトに効きます。このセッションの間だけ有効で、保存は Project Settings の Compute で行います。")
MYE_STR(Insp_ComputeColTarget, "Last target", "最終の実行先")
MYE_STR(Insp_ComputeColElements, "Elements", "要素数")
MYE_STR(Insp_ComputeColTransfer, "Up / Read (B)", "upload / readback (B)")
MYE_STR(Insp_ComputeColTime,  "CPU ms / GPU calls", "CPU ms / GPU 回数")
MYE_STR(Insp_ComputeColVersion, "CPU version", "CPU 版")
MYE_STR(Insp_ComputeColOverride, "Override",                "上書き")
MYE_STR(Insp_ComputeStateNotRun, "declared, not run yet",   "宣言あり・未実行")
MYE_STR(Insp_ComputeStateRan, "ran",                        "実行済み")
MYE_STR(Insp_ComputeStateNotDeclared, "FAILED: not declared", "失敗: 宣言なし")
MYE_STR(Insp_ComputeStateNoKernel, "declared, kernel file missing", "宣言あり・カーネルのファイル無し")
MYE_STR(Insp_ComputeStateLint, "kernel rejected",           "検査違反")
MYE_STR(Insp_ComputeTargetNone, "-",                        "-")
MYE_STR(Insp_ComputeTargetCpu, "CPU",                       "CPU")
MYE_STR(Insp_ComputeTargetGpu, "GPU",                       "GPU")
MYE_STR(Insp_ComputeTargetSubst, "CPU (substituted)",       "CPU (代替)")
MYE_STR(Insp_ComputeTargetFailed, "failed",                 "失敗")
MYE_STR(Insp_ComputeTargetSkipped, "skipped",               "スキップ")
MYE_STR(Insp_ComputeVersionUnknown, "-",                    "-")
MYE_STR(Insp_ComputeVersionMatch, "up to date",             "一致")
MYE_STR(Insp_ComputeVersionStaleCpp, "stale - rebuild GameLogic", "古い — GameLogic を再ビルド")
MYE_STR(Insp_ComputeVersionStaleCs, "waiting for C# recompile", "C# の再コンパイル待ち")
MYE_STR(Insp_ComputeVersionNone, "no CPU version",          "CPU 版なし")
MYE_STR(Insp_ComputeOverrideAuto, "Auto",                   "Auto")
MYE_STR(Insp_ComputeOverrideCpu, "CPU only",                "CPU 固定")
MYE_STR(Insp_ComputeDeclareCpp, "Add the kernel to COMPUTE_KERNELS(...) next to REGISTER_SCRIPT.",
                              "REGISTER_SCRIPT の隣の COMPUTE_KERNELS(...) にカーネル名を足してください。")
MYE_STR(Insp_ComputeDeclareCs, "Add the kernel to the [ComputeKernels(...)] attribute of the class.",
                              "クラスの [ComputeKernels(...)] 属性にカーネル名を足してください。")
MYE_STR(Insp_ComputeFileMissing, "No <name>.kernel.hlsl in assets/shaders/kernels.",
                              "assets/shaders/kernels に <name>.kernel.hlsl がありません。")
MYE_STR(Insp_ComputeLastFail, "Last failure reason",        "直近の失敗理由")
MYE_STR(Insp_AssetGone,       "(asset no longer exists)",   "(アセットが見つかりません)")
MYE_STR(Insp_MaterialFailed,  "(material parse failed)",    "(マテリアルの読み込みに失敗)")
MYE_STR(Insp_SoundFailed,     "(sound parse failed)",       "(サウンドの読み込みに失敗)")
MYE_STR(Insp_ImportSettings,  "Import Settings",            "インポート設定")
MYE_STR(Insp_Material,        "Material",                   "マテリアル")
MYE_STR(Insp_Variations,      "Variations",                 "バリエーション")
MYE_STR(Insp_Playback,        "Playback",                   "再生")
MYE_STR(Insp_3D,              "3D",                         "3D")
MYE_STR(Insp_LoopPoints,      "Loop points (frames)",       "ループ位置 (フレーム)")
MYE_STR(Insp_AddVariation,    "+ Add Variation",            "+ バリエーションを追加")
MYE_STR(Insp_Preview,         "Preview",                    "プレビュー")
MYE_STR(Insp_StopAll,         "Stop All",                   "すべて停止")
// マテリアルプレビューの形状トグル (M53)
MYE_STR(Insp_PreviewShape,    "shape",                      "形状")
MYE_STR(Insp_ShapeSphere,     "Sphere",                     "球")
MYE_STR(Insp_ShapeCube,       "Cube",                       "立方体")
MYE_STR(Insp_ShapePlane,      "Plane",                      "平面")
MYE_STR(Insp_PreviewNote,     "(preview uses the saved-in-editor values, not the file on disk)",
                              "(プレビューはエディタ上の値を使います。ディスク上のファイルではありません)")
MYE_STR(Insp_TipEmissive,     "Emissive strength. With RT GI on, the surface itself becomes an indirect light source",
                              "自己発光の強さ。RT GI が有効なら発光面がそのまま間接光の光源になる")
MYE_STR(Insp_TipReflClass,    "How conservatively this surface is reused when it appears IN a reflection "
                              "(not what it reflects). Heroes stay sharp, props are reused aggressively",
                              "この面が反射に「映るとき」の再利用の厳しさ (何を映すか、ではありません)。"
                              "主役ほど保守的 = にじませない、小物ほど積極的に再利用します")
MYE_STR(Insp_TipShadingModel, "Which BRDF lights this surface. Forward-only models are drawn after the deferred "
                              "lighting pass, without SSAO / SSR / decals / TAA velocity",
                              "この面を照らす BRDF。Forward 専用のモデルは Deferred の光パスの後に描かれ、"
                              "SSAO / SSR / デカール / TAA の速度は乗りません")
MYE_STR(Insp_GenerateMips,    "Generate Mips",              "ミップマップを生成")
MYE_STR(Insp_CookCompress,    "Cook Compress",              "圧縮 (cook)")
// M90e: モデルのメッシュ LOD (.meta の "lod")
MYE_STR(Insp_Lod,             "Mesh LOD",                   "メッシュ LOD")
MYE_STR(Insp_LodLevels,       "Extra stages (0 = off)",     "追加する段数 (0 = なし)")
MYE_STR(Insp_LodRatio,        "Triangle ratio, stage",      "三角形の比 段")
MYE_STR(Insp_LodScreenSize,   "Switch screen size (0 = auto), stage", "切り替える画面高さ比 (0 = 自動) 段")
MYE_STR(Insp_LodNote,         "Applying re-registers the meshes; the cook cache is rebuilt automatically.",
                              "適用するとメッシュを登録し直します。クックキャッシュは自動で作り直されます。")
MYE_STR(Insp_Srgb,            "sRGB",                       "sRGB")
MYE_STR(Insp_Transparent,     "transparent",                "半透明")
MYE_STR(Insp_PriorityNote,    "0 = unlimited. Higher priority wins when voices are stolen.",
                              "0 = 無制限。ボイスの奪い合いでは priority が高い方が勝ちます。")
MYE_STR(Insp_AttenNote,       "AudioSource can override these (overrideAttenuation).",
                              "AudioSource 側で上書きできます (overrideAttenuation)。")
MYE_STR(Insp_SpatialNote,     "spatial blend 0 = 2D. Sound is silent beyond max distance.",
                              "spatial blend 0 = 2D。max distance を超えると無音になります。")

// ---- 構成アセット (.actor.json / .prefab.json、M48d) ----
MYE_STR(Insp_ComposeSummary,  "%d entities, %d root(s)", "エンティティ %d 個 / ルート %d 個")
MYE_STR(Insp_ComposeMultiRoot, "Multiple roots are wrapped in a group on instantiation.",
                              "複数ルートは配置時にグループで包まれます。")
MYE_STR(Insp_ComposeInvalid,  "could not be loaded (needs \"actor\":1 or \"prefab\":1)",
                              "読み込めません (\"actor\":1 または \"prefab\":1 が必要です)")

// ---- fxstack アセット (M78c) ----
MYE_STR(Insp_FxStackFailed,   "(fxstack parse failed)",    "(fxstack の読み込みに失敗)")
MYE_STR(Insp_FxStackPasses,   "Passes",                    "パス一覧")
MYE_STR(Insp_FxStackKindPost, "Post",                      "ポスト")
MYE_STR(Insp_FxStackKindCs,   "Compute",                   "コンピュート")
MYE_STR(Insp_FxStackInsertion,"Insertion",                  "挿入点")
MYE_STR(Insp_FxStackPriority, "Priority",                  "優先度")
MYE_STR(Insp_FxStackProperties,"Properties",               "プロパティ")
MYE_STR(Insp_FxStackSave,     "Save",                      "保存")
MYE_STR(Insp_FxStackSaveOk,   "Saved.",                    "保存しました。")
MYE_STR(Insp_FxStackSaveFail, "Save failed.",              "保存に失敗しました。")

// ---- アセットブラウザ (M47b) ----
MYE_STR(Asset_Create,         "Create",              "作成")
MYE_STR(Asset_Folder,         "Folder",              "フォルダ")
MYE_STR(Asset_Scene,          "Scene",               "シーン")
MYE_STR(Asset_MaterialItem,   "Material",            "マテリアル")
MYE_STR(Asset_AnimationClip,  "Animation Clip",      "アニメーションクリップ")
MYE_STR(Asset_Actor,          "Actor",               "アクター")
MYE_STR(Asset_Sound,          "Sound",               "サウンド")
MYE_STR(Asset_Mixer,          "Mixer",               "ミキサー")
MYE_STR(Asset_CppScript,      "C++ Script",          "C++ スクリプト")
MYE_STR(Asset_CsScript,       "C# Script",           "C# スクリプト")
MYE_STR(Asset_ShaderMenu,     "Shader",              "シェーダー")
MYE_STR(Asset_PostShader,     "Post Shader",         "ポストシェーダ")
MYE_STR(Asset_ComputeShader,  "Compute Shader",      "コンピュートシェーダ")
MYE_STR(Asset_FxStack,        "Effect Stack",        "エフェクトスタック")
MYE_STR(Asset_PostEffectSet,  "Post Effect Set",     "ポストエフェクトセット")
MYE_STR(Asset_ShowInExplorer, "Show in Explorer",    "エクスプローラーで表示")
MYE_STR(Asset_RenameItem,     "Rename",              "名前を変更")
MYE_STR(Asset_ImportSettings, "Import Settings...",  "インポート設定...")
MYE_STR(Asset_CompressDds,    "Compress to DDS",     "DDS に圧縮")
MYE_STR(Asset_RebuildScripts, "Rebuild Scripts",     "スクリプトを再ビルド")
MYE_STR(Asset_CompileCs,      "Compile C# Scripts",  "C# をコンパイル")
MYE_STR(Asset_TipRebuild,     "Regenerate + build the C++ scripts (GameLogic.dll) and hot-reload",
                              "C++ スクリプト (GameLogic.dll) を再生成 + ビルドしてホットリロード")
MYE_STR(Asset_TipCompileCs,   "Compile the C# scripts (assets\\scripts\\*.cs) in-engine (Roslyn)",
                              "C# スクリプト (assets\\scripts\\*.cs) をエンジン内でコンパイル (Roslyn)")
MYE_STR(Asset_NameField,      "Name",                "名前")

// ---- アセットブラウザ M51i (検索 / 型フィルタ / 削除 / 複製) ----
MYE_STR(Asset_DuplicateItem,  "Duplicate",           "複製")
MYE_STR(Asset_SearchHint,     "Search (subfolders included)", "検索 (サブフォルダ含む)")
MYE_STR(Asset_FilterAll,      "All types",           "すべての種類")
MYE_STR(Asset_ClearFilter,    "Clear",               "解除")
MYE_STR(Asset_TrashNote,      "It is moved to the Recycle Bin (recoverable).",
                              "ごみ箱へ移動します (元に戻せます)。")
MYE_STR(Asset_DeleteMsg,      "Delete \"%s\"",       "\"%s\" を削除します")
MYE_STR(Popup_DeleteAsset,    "Delete Asset###DeleteAsset", "アセットを削除###DeleteAsset")
MYE_STR(Type_Texture,         "Texture",             "テクスチャ")
MYE_STR(Type_Model,           "Model",               "モデル")
MYE_STR(Type_Prefab,          "Prefab",              "プレハブ")
MYE_STR(Type_Controller,      "Animator Controller", "アニメーターコントローラー")
MYE_STR(Type_Audio,           "Audio File (wav/ogg)", "音声ファイル (wav/ogg)")
MYE_STR(Type_Script,          "Script",              "スクリプト")
MYE_STR(Type_Shader,          "Shader",              "シェーダー")
MYE_STR(Type_FxStack,         "Effect Stack",        "エフェクトスタック")
MYE_STR(Type_Schema,          "Component Schema",    "コンポーネントスキーマ")

// ---- プロジェクトマネージャ / Hub (M47b) ----
MYE_STR(Hub_Title,            "MyEngine Hub",              "MyEngine Hub")
MYE_STR(Hub_NewProject,       "New project",               "新規プロジェクト")
MYE_STR(Hub_OpenExisting,     "Open existing",             "既存を開く")
MYE_STR(Hub_Empty,            "(no projects — create one on the right)",
                              "(プロジェクトがありません — 右側から作成してください)")
MYE_STR(Hub_TipOpen,          "Double-click to open the project (restarts the editor)",
                              "ダブルクリックでプロジェクトを開く (エディタを再起動します)")
MYE_STR(Hub_RemoveFromList,   "Remove from list",          "リストから外す")
MYE_STR(Hub_Remove,           "Remove",                    "外す")
MYE_STR(Hub_Open,             "Open",                      "開く")
MYE_STR(Hub_Template,         "Template",                  "テンプレート")
MYE_STR(Hub_Location,         "Location",                  "場所")
MYE_STR(Hub_PathField,        "Path",                      "パス")
MYE_STR(Hub_NameField,        "Name",                      "名前")
MYE_STR(Hub_Change,           "Change",                    "変更")
MYE_STR(Hub_TrashNote,        "The folder is moved to the Recycle Bin (recoverable).",
                              "フォルダごと ごみ箱へ移動します (元に戻せます)。")
MYE_STR(Hub_DeleteMsg,        "Delete the project \"%s\"", "プロジェクト \"%s\" を削除します")
MYE_STR(Hub_TipEngineVer,     "Created with engine %s (current: %s)",
                              "エンジン %s で作成 (現在: %s)")

// ---- Launcher (M98b)。MyEngineLauncher.exe の画面 ----
MYE_STR(Launcher_Title,         "MyEngine Launcher",        "MyEngine Launcher")
MYE_STR(Launcher_SelfVersion,   "Launcher %s",              "Launcher %s")
MYE_STR(Launcher_Latest,        "Latest release",           "最新版")
MYE_STR(Launcher_Checking,      "Checking for the latest release...",
                                "最新版を確認しています...")
MYE_STR(Launcher_CheckFailed,   "Could not get the latest release: %s",
                                "最新版を取得できませんでした: %s")
MYE_STR(Launcher_NoRelease,     "No release has been published yet.",
                                "まだ公開された版がありません。")
MYE_STR(Launcher_LatestLine,    "MyEngine %s  (published %s)", "MyEngine %s  (公開日 %s)")
MYE_STR(Launcher_Install,       "Install",                  "インストール")
MYE_STR(Launcher_AlreadyInstalled, "Installed",             "インストール済み")
MYE_STR(Launcher_Retry,         "Check again",              "もう一度確認")
MYE_STR(Launcher_ReleaseNotes,  "Release notes",            "リリースノート")
MYE_STR(Launcher_InstalledList, "Installed versions",       "インストール済みの版")
MYE_STR(Launcher_NoneInstalled, "No version is installed yet. Install the latest release above.",
                                "まだ版が入っていません。上の最新版をインストールしてください。")
MYE_STR(Launcher_Launch,        "Launch",                   "起動")
MYE_STR(Launcher_OpenFolder,    "Open folder",              "フォルダを開く")
MYE_STR(Launcher_NewestMark,    "(newest)",                 "(最新)")
MYE_STR(Launcher_DeleteTitle,   "Delete version###LauncherDelete", "版の削除###LauncherDelete")
MYE_STR(Launcher_DeleteMsg,     "Delete MyEngine %s? Your projects are not deleted.",
                                "MyEngine %s を削除しますか？ プロジェクトは消えません。")
MYE_STR(Launcher_StageChecking, "Checking...",              "確認中...")
MYE_STR(Launcher_StageDownloading, "Downloading",           "ダウンロード中")
MYE_STR(Launcher_StageVerifying, "Verifying the download",  "ダウンロードを照合中")
MYE_STR(Launcher_StageExtracting, "Extracting",             "展開中")
MYE_STR(Launcher_StageFinishing, "Finishing",               "仕上げ中")
MYE_STR(Launcher_StageDeleting, "Deleting",                 "削除中")
MYE_STR(Launcher_InstallDone,   "Installed MyEngine %s.",   "MyEngine %s をインストールしました。")
MYE_STR(Launcher_InstallFailed, "Install failed: %s",       "インストールに失敗しました: %s")
MYE_STR(Launcher_DeleteFailed,  "Could not delete: %s",     "削除できませんでした: %s")
MYE_STR(Launcher_LaunchFailed,  "Could not start the editor: %s",
                                "エディタを起動できませんでした: %s")
MYE_STR(Launcher_Cancelled,     "Cancelled.",               "取り消しました。")
MYE_STR(Launcher_UpdateMode,    "Updating MyEngine. The editor reopens %s when done.",
                                "MyEngine を更新しています。終わるとエディタで %s を開き直します。")
MYE_STR(Launcher_InstallPlace,  "You choose the folder at each install (about 400 MB per version). Last used: %s",
                                "インストール先はインストールのたびに選びます (1 版あたり約 400 MB)。前回: %s")
MYE_STR(Launcher_PickInstallDir, "Choose where to install MyEngine (a folder for the version is created inside)",
                                "MyEngine のインストール先を選ぶ (中に版のフォルダを作ります)")
MYE_STR(Launcher_InstallDirInsideEngine, "That folder is inside an installed version. Choose another folder.",
                                "そのフォルダはインストール済みの版の中です。別のフォルダを選んでください。")
MYE_STR(Launcher_RunSetup,       "Run setup (installs missing VC++ / .NET 8 / Git)",
                                "セットアップを実行 (足りない VC++ / .NET 8 / Git を入れる)")
MYE_STR(Launcher_SelfUpdateAvail, "A newer Launcher (%s) is available.", "新しい Launcher (%s) があります。")
MYE_STR(Launcher_SelfUpdate,     "Update the Launcher",     "Launcher を更新")
MYE_STR(Launcher_AddToStartMenu, "Add to Start menu",       "スタートメニューに追加")
MYE_STR(Launcher_AddedToStartMenu, "Added MyEngine Launcher to the Start menu.", "スタートメニューに MyEngine Launcher を追加しました。")
MYE_STR(Launcher_AddToStartMenuFailed, "Could not add to the Start menu: %s", "スタートメニューに追加できませんでした: %s")
MYE_STR(Launcher_SelfUpdateFailed, "Could not update the Launcher: %s",
                                "Launcher を更新できませんでした: %s")

// ---- エディタの更新確認 (M98d) ----
MYE_STR(Win_Update,             "Update###Update",          "更新###Update")
MYE_STR(Upd_Current,            "Current version: %s",      "今の版: %s")
MYE_STR(Upd_Checking,           "Checking for updates...",  "更新を確認しています...")
MYE_STR(Upd_NotChecked,         "Not checked yet.",         "まだ確認していません。")
MYE_STR(Upd_Failed,             "Could not check for updates: %s", "更新を確認できませんでした: %s")
MYE_STR(Upd_NoRelease,          "No release has been published yet.", "まだ公開された版がありません。")
MYE_STR(Upd_UpToDate,           "You have the latest version.", "最新の版を使っています。")
MYE_STR(Upd_Available,          "MyEngine %s is available (published %s).", "MyEngine %s が公開されています (公開日 %s)。")
MYE_STR(Upd_Notes,              "Release notes",            "リリースノート")
MYE_STR(Upd_UpdateRestart,      "Update and restart",       "更新して再起動")
MYE_STR(Upd_DevBuild,           "This editor runs from a source build, not a Launcher install. Update it with git.",
                                "このエディタはソースからのビルドで動いています (Launcher で入れた版ではありません)。git で更新してください。")
MYE_STR(Upd_NoLauncher,         "MyEngineLauncher.exe was not found. Get it from the Releases page.",
                                "MyEngineLauncher.exe が見つかりません。Releases のページから入手してください。")
MYE_STR(Upd_CheckNow,           "Check now",                "今すぐ確認")
MYE_STR(Upd_OpenReleases,       "Open the Releases page",   "Releases のページを開く")
MYE_STR(Upd_AutoCheck,          "Check for updates at startup (once a day)", "起動時に更新を確認する (1 日 1 回)")
MYE_STR(Upd_Toast,              "MyEngine %s is available. Help > Check for Updates to update.",
                                "MyEngine %s が公開されています。ヘルプ → 更新を確認 から更新できます。")
MYE_STR(Upd_LaunchFailed,       "Could not start the Launcher: %s", "Launcher を起動できませんでした: %s")
MYE_STR(About_Title,            "About MyEngine###AboutMyEngine", "MyEngine について###AboutMyEngine")
MYE_STR(About_Version,          "Version %s",               "バージョン %s")
MYE_STR(About_Build,            "Build %s (%s)",            "ビルド %s (%s)")
MYE_STR(About_Install,          "Installed at: %s",         "インストール先: %s")
MYE_STR(About_SourceBuild,      "Running from a source build", "ソースからのビルドで動いています")

// ---- オーディオミキサー (M47b) ----
MYE_STR(Mixer_Asset,          "mixer asset",   "ミキサーアセット")
MYE_STR(Mixer_AddBus,         "+ Add Bus",     "+ バスを追加")
MYE_STR(Mixer_Remove,         "Remove",        "削除")
MYE_STR(Mixer_ReloadDefault,  "Reload Default", "既定を読み直す")
MYE_STR(Mixer_Reverb,         "Reverb",        "リバーブ")
MYE_STR(Mixer_Preset,         "preset",        "プリセット")
MYE_STR(Mixer_WetDry,         "wet/dry",       "wet/dry")
MYE_STR(Mixer_TipRename,      "click to rename", "クリックで名前を変更")
MYE_STR(Mixer_NoReverb,       "(Default = no reverb)", "(Default = リバーブ無し)")
MYE_STR(Mixer_CreateFromAb,   "(create one from the Asset Browser)",
                              "(アセットブラウザから作成してください)")
MYE_STR(Mixer_NoDevice,       "audio device is not available (--no-audio) — faders are inert",
                              "オーディオデバイスが使えません (--no-audio) — フェーダーは効きません")
MYE_STR(Mixer_NoSystem,       "audio system is not available", "オーディオシステムが使えません")
MYE_STR(Mixer_NoReverbBus,    "reverb bus is unavailable on this device",
                              "この環境ではリバーブバスが使えません")
MYE_STR(Mixer_AcousticOverride, "(acoustics override this preset)", "(音響が上書き中)")

// ---- アニメーター (M47b) ----
MYE_STR(Anim_SelectEntity,    "Select an entity that has an AnimatorController component.",
                              "AnimatorController を持つエンティティを選択してください。")
MYE_STR(Anim_UnknownCtrl,     "AnimatorController references an unknown .controller.json.",
                              "AnimatorController が未知の .controller.json を参照しています。")
MYE_STR(Anim_NoCtrlLibrary,   "(no controller library)", "(コントローラライブラリがありません)")
MYE_STR(Anim_ClickNode,       "(click a node to edit)",  "(ノードをクリックすると編集できます)")
MYE_STR(Anim_Controller,      "Controller: %s",          "コントローラ: %s")
MYE_STR(Anim_Current,         "Current: %s",             "現在: %s")
MYE_STR(Anim_State,           "State: %s",               "ステート: %s")
MYE_STR(Anim_Transitions,     "Transitions",             "遷移")
MYE_STR(Anim_Conditions,      "Conditions:",             "条件:")
MYE_STR(Anim_ParamsLive,      "Parameters (live)",       "パラメータ (実行中)")
MYE_STR(Anim_AddState,        "Add State",               "ステートを追加")
MYE_STR(Anim_AddTransition,   "Add Transition",          "遷移を追加")
MYE_STR(Anim_AddCondition,    "+ condition",             "+ 条件")
MYE_STR(Anim_AddParam,        "+ param",                 "+ パラメータ")

// ---- アニメーション (M47b) ----
MYE_STR(Clip_SelectEntity,    "(select an entity)",       "(エンティティを選択してください)")
MYE_STR(Clip_NoAnimator,      "'%s' has no Animator.",    "'%s' に Animator がありません。")
MYE_STR(Clip_CreateClip,      "Create Clip + Animator",   "クリップ + Animator を作成")
MYE_STR(Clip_Name,            "Clip: %s",                 "クリップ: %s")
MYE_STR(Clip_Length,          "Length (ticks)",           "長さ (tick)")
MYE_STR(Clip_Play,            "Play",                     "再生")
MYE_STR(Clip_Preview,         "Preview",                  "プレビュー")
MYE_STR(Clip_Record,          "Record",                   "記録")
MYE_STR(Clip_KeyAtTick,       "Key at current tick:",     "現在の tick のキー:")
MYE_STR(Clip_Position,        "Position",                 "位置")
MYE_STR(Clip_Rotation,        "Rotation",                 "回転")
MYE_STR(Clip_Scale,           "Scale",                    "拡縮")
MYE_STR(Clip_DeleteKeys,      "Delete keys @tick",        "この tick のキーを削除")

// ---- サウンドジェネレータ (M47b) ----
MYE_STR(SndGen_Presets,       "Presets",           "プリセット")
MYE_STR(SndGen_Waveform,      "Waveform",          "波形")
MYE_STR(SndGen_Duty,          "Duty",              "デューティ比")
MYE_STR(SndGen_FreqStart,     "Freq start (Hz)",   "開始周波数 (Hz)")
MYE_STR(SndGen_FreqEnd,       "Freq end (Hz)",     "終了周波数 (Hz)")
MYE_STR(SndGen_Duration,      "Duration (s)",      "長さ (秒)")
MYE_STR(SndGen_Amplitude,     "Amplitude",         "振幅")
MYE_STR(SndGen_Envelope,      "Envelope (ADSR)",   "エンベロープ (ADSR)")
MYE_STR(SndGen_Attack,        "Attack (s)",        "アタック (秒)")
MYE_STR(SndGen_Decay,         "Decay (s)",         "ディケイ (秒)")
MYE_STR(SndGen_Sustain,       "Sustain",           "サステイン")
MYE_STR(SndGen_Release,       "Release (s)",       "リリース (秒)")
MYE_STR(SndGen_AdsrNote,      "(A+D+R is scaled down proportionally if it exceeds the duration)",
                              "(A+D+R が全長を超えると比例縮小されます)")
MYE_STR(SndGen_Format,        "Format",            "フォーマット")
MYE_STR(SndGen_SampleRate,    "Sample rate",       "サンプルレート")
MYE_STR(SndGen_Mono,          "Mono",              "モノラル")
MYE_STR(SndGen_Stereo,        "Stereo",            "ステレオ")
MYE_STR(SndGen_PreviewSec,    "Preview",           "プレビュー")
MYE_STR(SndGen_SaveSec,       "Save",              "保存")
MYE_STR(SndGen_AudioDisabled, "(audio disabled)",  "(オーディオ無効)")
MYE_STR(SndGen_NoiseSeed,     "Noise seed: %llu",  "ノイズシード: %llu")

// ---- GameObject 生成メニュー (M47b) ----
// **メニューの表示名だけ**を訳す。生成されるオブジェクト名 ("Cube" 等) は英語のまま —
// NameComponent はシーン JSON に載り WorldHasher の入力にもなる「データ」なので触らない
MYE_STR(Create_Empty,         "Create Empty",      "空のオブジェクト")
MYE_STR(Create_3DObject,      "3D Object",         "3D オブジェクト")
MYE_STR(Create_Cube,          "Cube",              "キューブ")
MYE_STR(Create_Sphere,        "Sphere",            "スフィア")
MYE_STR(Create_Plane,         "Plane",             "平面")
MYE_STR(Create_Quad,          "Quad",              "クアッド")
MYE_STR(Create_Cylinder,      "Cylinder",          "シリンダー")
MYE_STR(Create_Capsule,       "Capsule",           "カプセル")
MYE_STR(Create_Terrain,       "Terrain",           "地形")
MYE_STR(Create_NavMeshSurface, "NavMesh Surface",  "ナビメッシュサーフェス") // M82b
MYE_STR(Create_NavMeshObstacle, "NavMesh Obstacle", "ナビメッシュ障害物") // M82f
MYE_STR(Create_NavMeshModifier, "NavMesh Modifier", "ナビメッシュモディファイア") // M82g
MYE_STR(Create_NavMeshLink,   "NavMesh Link",      "ナビメッシュリンク") // M82h
MYE_STR(Create_Light,         "Light",             "ライト")
MYE_STR(Create_DirLight,      "Directional Light", "平行光")
MYE_STR(Create_PointLight,    "Point Light",       "ポイントライト")
MYE_STR(Create_SpotLight,     "Spot Light",        "スポットライト")
MYE_STR(Create_Audio,         "Audio",             "オーディオ")
MYE_STR(Create_AudioSource,   "Audio Source",      "オーディオソース")
MYE_STR(Create_AudioListener, "Audio Listener",    "オーディオリスナー")
MYE_STR(Create_Camera,        "Camera",            "カメラ")
MYE_STR(Create_2D,            "2D",                "2D") // M94
MYE_STR(Create_Sprite2D,      "Sprite",            "スプライト") // M94
MYE_STR(Create_Tilemap,       "Tilemap",           "タイルマップ") // M94j
MYE_STR(Create_Light2D,       "Light 2D",          "2D ライト") // M94o
MYE_STR(Create_Line2D,        "Line",              "2D 折れ線") // M94r
MYE_STR(Create_SpriteShape,   "Sprite Shape",      "スプライトシェイプ") // M94s
MYE_STR(Create_Effector2D,    "Effector 2D",       "2D エフェクター") // M94t
MYE_STR(Create_GridAgent2D,   "Grid Agent 2D",     "2D グリッドエージェント") // M94u
MYE_STR(Create_Camera2D,      "Camera 2D",         "2D カメラ") // M94v
MYE_STR(Create_Part,          "Part (with Bounds)", "部位 (範囲付き)")
// M60g2: ラグドール生成器 (右クリック対象の SkinnedMesh のスケルトンから組む)
MYE_STR(Create_Ragdoll,       "Ragdoll (from Skeleton)", "ラグドール (スケルトンから)")
MYE_STR(Create_RagdollNoSkin, "Needs a Skinned Mesh with a skeleton", "スケルトン付きのスキンメッシュが必要です")
// M51f: UI オーサリング (生成メニュー)
MYE_STR(Create_UI,            "UI",                "UI")
MYE_STR(Create_UIPanel,       "Panel",             "パネル")
MYE_STR(Create_UIImage,       "Image",             "画像")
MYE_STR(Create_UIButton,      "Button",            "ボタン")
MYE_STR(Create_UIText,        "Text",              "テキスト")
MYE_STR(Create_UICanvas,      "Canvas",            "キャンバス")
// M75e: 自動レイアウトの器 (RectTransform + UILayoutGroup)
MYE_STR(Create_UIHLayout,     "Horizontal Layout Group", "水平レイアウトグループ")
MYE_STR(Create_UIVLayout,     "Vertical Layout Group",   "垂直レイアウトグループ")
MYE_STR(Create_UIGridLayout,  "Grid Layout Group",       "グリッドレイアウトグループ")
// M75f: ウィジェット (子構成込み)
MYE_STR(Create_UIToggle,      "Toggle",            "トグル")
MYE_STR(Create_UISlider,      "Slider",            "スライダー")
// M75g: スクロールとドロップダウン (子構成込み)
MYE_STR(Create_UIScrollbar,   "Scrollbar",         "スクロールバー")
MYE_STR(Create_UIScrollView,  "Scroll View",       "スクロールビュー")
MYE_STR(Create_UIDropdown,    "Dropdown",          "ドロップダウン")
MYE_STR(Create_UIInputField,  "Input Field",       "入力欄 (Input Field)")

// ---- 統計ウィンドウ / 未保存確認 (M47b) ----
MYE_STR(Stats_Fps,            "FPS: %.1f (%.3f ms)",        "FPS: %.1f (%.3f ms)")
MYE_STR(Stats_Frame,          "Frame: %llu / Tick: %llu",   "フレーム: %llu / Tick: %llu")
MYE_STR(Stats_Entities,       "Entities: %u",               "エンティティ: %u")
MYE_STR(Stats_PlayState,      "Play state: %s",             "再生状態: %s")
MYE_STR(Stats_Editing,        "Editing",                    "編集中")
MYE_STR(Stats_Playing,        "Playing",                    "再生中")
MYE_STR(Stats_Paused,         "Paused",                     "一時停止")
MYE_STR(Stats_GameLogic,      "GameLogic: %s (v%u, %u scripts)",
                              "GameLogic: %s (v%u, スクリプト %u 個)")
MYE_STR(Confirm_UnsavedBody,  "The scene has unsaved changes. Save them?",
                              "シーンに未保存の変更があります。保存しますか？")
MYE_STR(Confirm_Save,         "Save",       "保存する")
MYE_STR(Confirm_DontSave,     "Don't Save", "保存しない")
MYE_STR(Popup_ExternalSceneChange, "Scene Changed Outside the Editor###ExternalSceneChange",
                              "エディタの外でシーンが変更されました###ExternalSceneChange")
MYE_STR(ExtScene_Body,        "This scene file was changed outside the editor, and you have unsaved changes.",
                              "このシーンのファイルがエディタの外で変更されました。こちらにも未保存の変更があります。")
MYE_STR(ExtScene_Note,        "Load: apply the file's content to the open scene. Objects you added and have not saved are kept.\nKeep my edits: ignore the file's change. Your next save will overwrite the file.",
                              "読み込む: ファイルの内容を開いているシーンへ反映します。まだ保存していない追加分は残ります。\n自分の編集を保つ: ファイルの変更は反映しません。次に保存するとファイルを上書きします。")
MYE_STR(ExtScene_Load,        "Load the file",     "読み込む")
MYE_STR(ExtScene_Keep,        "Keep my edits",     "自分の編集を保つ")
MYE_STR(ExtScene_Gone,        "The scene file was deleted outside the editor, so the change was dropped.",
                              "シーンのファイルがエディタの外で削除されたため、変更の反映を取りやめました。")
MYE_STR(ExtScene_Failed,      "Could not read the changed scene file, so it was not applied.",
                              "変更されたシーンのファイルを読めなかったため、反映しませんでした。")
MYE_STR(AiChg_PendingExternal, "The open scene differs from the file on disk: an outside change is waiting for your decision (play mode, unsaved edits).",
                              "開いているシーンはディスクのファイルと食い違っています: 外部の変更が判断待ちです (再生中・未保存の編集)。")
// ★再生中の ctx.scene は文書ではなく動いている世界 (LoadScene で別シーンにもなる)。保存を止める
MYE_STR(Save_BlockedPlaying,  "Cannot save while playing. Stop first, then save.",
                              "再生中は保存できません。停止してから保存してください。")
MYE_STR(SceneSwitch_BlockedPlaying, "Cannot switch scenes while playing. Stop first.",
                                    "再生中はシーンを切り替えられません。停止してから操作してください。")
// ★M70a: 型を引けなかったコンポーネントを抱えたまま保存したときの告知。**黙って通すと
// 「保存は成功したのに次に開くと値が既定へ戻る」に見える**ので、保持したことを必ず言う
MYE_STR(Save_UnknownKept,     "Saved with %d unknown component(s) kept as-is.",
                              "未知のコンポーネント %d 個を保持したまま保存しました。")

// ---- インスペクター: オーディオ/マテリアルの手書きラベル (M47b) ----
MYE_STR(Insp_Bus,             "bus",              "バス")
MYE_STR(Insp_Volume,          "volume",           "音量")
MYE_STR(Insp_VolumeRandom,    "volume random",    "音量のランダム幅")
MYE_STR(Insp_Pitch,           "pitch",            "ピッチ")
MYE_STR(Insp_PitchRandom,     "pitch random",     "ピッチのランダム幅")
MYE_STR(Insp_Loop,            "loop",             "ループ")
MYE_STR(Insp_StreamBgm,       "stream (BGM)",     "ストリーム (BGM)")
MYE_STR(Insp_LoopStart,       "loop start",       "ループ開始")
MYE_STR(Insp_LoopEnd,         "loop end",         "ループ終了")
MYE_STR(Insp_Priority,        "priority",         "優先度")
MYE_STR(Insp_MaxInstances,    "max instances",    "同時再生数の上限")
MYE_STR(Insp_Weight,          "weight",           "重み")
MYE_STR(Insp_SpatialBlend,    "spatial blend",    "spatial blend")
MYE_STR(Insp_MinDistance,     "min distance",     "最小距離")
MYE_STR(Insp_MaxDistance,     "max distance",     "最大距離")
MYE_STR(Insp_Rolloff,         "rolloff",          "減衰カーブ")
MYE_STR(Insp_Doppler,         "doppler",          "ドップラー")
MYE_STR(Insp_ReverbSend,      "reverb send",      "リバーブ送り")
MYE_STR(Insp_Revert,          "Revert",           "戻す")

// ---- アニメーター: ノード/遷移の手書きラベル (M47b) ----
MYE_STR(Anim_Clip,            "property clip", "プロパティクリップ")
MYE_STR(Anim_Name,            "name",         "名前")
MYE_STR(Anim_Speed,           "speed",        "速度")
MYE_STR(Anim_Loop,            "loop",         "ループ")
MYE_STR(Anim_From,            "from",         "遷移元")
MYE_STR(Anim_To,              "to",           "遷移先")
MYE_STR(Anim_Duration,        "duration",     "所要 tick")
MYE_STR(Anim_HasExitTime,     "hasExitTime",  "終了待ち")
MYE_STR(Anim_TriggerCond,     "(true while set)", "(立っていれば真)")
MYE_STR(Anim_Val,             "val",          "値")
MYE_STR(Anim_TransitionRow,   "-> %s (%d/%d)", "-> %s (%d/%d)")

// ---- アニメーター: 骨の駆動とポーズの層 (M89g) ----
MYE_STR(Anim_SkelKind,        "skeleton",          "骨の駆動")
MYE_STR(Anim_SkelNone,        "none",              "なし")
MYE_STR(Anim_SkelClip,        "single clip",       "クリップ 1 本")
MYE_STR(Anim_SkelBlend1D,     "1D blend",          "1D ブレンド")
MYE_STR(Anim_SkelBlend2D,     "2D blend",          "2D ブレンド")
MYE_STR(Anim_SkelClipName,    "bone clip",         "骨クリップ")
MYE_STR(Anim_NotInModel,      "(not in model)",    "(モデルに無い)")
MYE_STR(Anim_NoSkinnedModel,  "(no skinned model under this entity)", "(この下に骨付きモデルがありません)")
MYE_STR(Anim_BlendParam,      "param",             "パラメータ")
MYE_STR(Anim_BlendParamX,     "x param",           "x のパラメータ")
MYE_STR(Anim_BlendParamY,     "y param",           "y のパラメータ")
MYE_STR(Anim_BlendChildren,   "children (clip / position / weight)", "子 (クリップ / 位置 / 重み)")
MYE_STR(Anim_AddBlendChild,   "+ child",           "+ 子")
MYE_STR(Anim_PoseLayers,      "Pose layers (live)", "ポーズの層 (実行中)")
MYE_STR(Anim_LegacyPose,      "(not driven by the controller)", "(コントローラの駆動なし)")
MYE_STR(Anim_Phase,           "phase",             "位相")
// ---- 骨アニメのプレビュー窓 (M89n) ----
MYE_STR(AnimPrev_NoTarget,    "Select a character with an Animator Controller or a Skinned Mesh.", "Animator Controller か Skinned Mesh を持つキャラを選んでください")
MYE_STR(AnimPrev_Reload,      "Reload###animprev_reload", "読み直す###animprev_reload")
MYE_STR(AnimPrev_ModeClip,    "Clip###animprev_mode_clip", "クリップ###animprev_mode_clip")
MYE_STR(AnimPrev_ModeState,   "State###animprev_mode_state", "ステート###animprev_mode_state")
MYE_STR(AnimPrev_Bones,       "Bones###animprev_bones", "骨###animprev_bones")
MYE_STR(AnimPrev_NoClips,     "(the model has no named skeletal clips)", "(モデルに名前付きの骨クリップがありません)")
MYE_STR(AnimPrev_Clip,        "Clip###animprev_clip", "クリップ###animprev_clip")
MYE_STR(AnimPrev_NoStates,    "(no state drives the skeleton)", "(骨を駆動するステートがありません)")
MYE_STR(AnimPrev_State,       "State###animprev_state", "ステート###animprev_state")
MYE_STR(AnimPrev_ParamX,      "Blend X###animprev_x", "ブレンド X###animprev_x")
MYE_STR(AnimPrev_ParamY,      "Blend Y###animprev_y", "ブレンド Y###animprev_y")
MYE_STR(AnimPrev_Play,        "Play###animprev_play", "再生###animprev_play")
MYE_STR(AnimPrev_Pause,       "Pause###animprev_pause", "一時停止###animprev_pause")
MYE_STR(AnimPrev_Hint,        "Drag to orbit, wheel to zoom", "ドラッグで回転、ホイールで拡大縮小")
MYE_STR(AnimPrev_Trail,       "Root trail###animprev_trail", "ルートの軌跡###animprev_trail")
MYE_STR(AnimPrev_EventLaneHint, "Click an event to select, drag to move, double-click empty space to add", "印をクリックで選択、ドラッグで移動、空いた所をダブルクリックで追加")
MYE_STR(AnimPrev_EventsOf,    "Events of clip:", "イベントの対象クリップ:")
MYE_STR(AnimPrev_AddEvent,    "Add event###animprev_add_event", "イベントを追加###animprev_add_event")
MYE_STR(AnimPrev_DeleteEvent, "Delete###animprev_delete_event", "削除###animprev_delete_event")
MYE_STR(AnimPrev_EvName,      "Name###animprev_ev_name", "名前###animprev_ev_name")
MYE_STR(AnimPrev_EvTick,      "Tick###animprev_ev_tick", "位置 (tick)###animprev_ev_tick")
MYE_STR(AnimPrev_EvKind,      "Kind###animprev_ev_kind", "種類###animprev_ev_kind")
MYE_STR(AnimPrev_EvMinWeight, "Min weight###animprev_ev_minweight", "最小の重み###animprev_ev_minweight")
MYE_STR(AnimPrev_EvJoint,     "Joint###animprev_ev_joint", "ジョイント###animprev_ev_joint")
MYE_STR(AnimPrev_EvJointNone, "(entity position)", "(エンティティの位置)")
MYE_STR(AnimPrev_EvValue,     "Value###animprev_ev_value", "値###animprev_ev_value")
MYE_STR(AnimPrev_EvInt,       "Int###animprev_ev_int", "整数###animprev_ev_int")
MYE_STR(AnimPrev_EvSound,     "Sound###animprev_ev_sound", "音###animprev_ev_sound")
MYE_STR(AnimPrev_EvVolume,    "Volume###animprev_ev_volume", "音量###animprev_ev_volume")
MYE_STR(AnimPrev_EvPitch,     "Pitch###animprev_ev_pitch", "ピッチ###animprev_ev_pitch")
MYE_STR(AnimPrev_EvPrefab,    "Prefab###animprev_ev_prefab", "プレハブ###animprev_ev_prefab")
MYE_STR(AnimPrev_EvLoudness,  "Loudness###animprev_ev_loudness", "音の大きさ###animprev_ev_loudness")
MYE_STR(AnimPrev_EvRange,     "Range (m)###animprev_ev_range", "届く距離 (m)###animprev_ev_range")
MYE_STR(AnimPrev_EvDisturbRadius,  "Radius (m)###animprev_ev_dradius", "半径 (m)###animprev_ev_dradius")
MYE_STR(AnimPrev_EvDisturbSpeed,   "Speed (m/s)###animprev_ev_dspeed", "速さ (m/s)###animprev_ev_dspeed")
MYE_STR(AnimPrev_EvDisturbShape,   "Shape###animprev_ev_dshape", "形###animprev_ev_dshape")
MYE_STR(AnimPrev_EvDisturbDir,     "Direction###animprev_ev_ddir", "向き###animprev_ev_ddir")
MYE_STR(AnimPrev_EvDisturbCone,    "Cone half angle (deg)###animprev_ev_dcone", "円錐の半角 (度)###animprev_ev_dcone")
MYE_STR(AnimPrev_EvDisturbDensity, "Density delta###animprev_ev_ddensity", "密度の増減###animprev_ev_ddensity")
MYE_STR(AnimPrev_EvDisturbTrail,   "Trail depth###animprev_ev_dtrail", "跡の深さ###animprev_ev_dtrail")
MYE_STR(AnimPrev_EvDisturbRipple,  "Ripple (m)###animprev_ev_dripple", "波紋 (m)###animprev_ev_dripple")

// ---- アニメーション: 補足 (M47b) ----
MYE_STR(Clip_TipPreview,      "Preview: scrub to see the pose (restored on exit).\n"
                              "Record: edit the transform (gizmo) to auto-key at the current tick.",
                              "プレビュー: スクラブでポーズを確認できます (終了時に元へ戻ります)。\n"
                              "記録: ギズモで動かすと現在の tick に自動でキーが打たれます。")
MYE_STR(Insp_NoneItem,        "(none)", "(なし)")
// 衝突マスクのポップアップ内ボタン (上の mask_all/mask_none とは別のポップアップ)
MYE_STR(Insp_MaskAll,         "Everything", "すべて")
MYE_STR(Insp_MaskNone,        "Nothing",    "なし")
MYE_STR(Insp_StreamNote,      "(stream: plays on the BGM lane — previewing another stream sound crossfades)",
                              "(ストリーム: BGM レーンで再生されます。別のストリーム音を試聴するとクロスフェードします)")
MYE_STR(Insp_LoopEndNote1,    "end <= start means \"to the end\". Applies to stream + loop only:",
                              "end <= start は「最後まで」の意味です。stream + loop のときだけ効きます:")
MYE_STR(Insp_LoopEndNote2,    "the stream seeks back sample-exactly, so the seam is inaudible.",
                              "ストリームはサンプル単位で正確に巻き戻るので、継ぎ目は聞こえません。")

// ---- Hub: 補足 (M47b) ----
MYE_STR(Hub_EngineVer,        "engine %s",   "エンジン %s")

// ---- ユーザー向けログ (M47c) ----
// MYE_LOG_* に「書式として」渡す。Warn/Error は ToastCenter がそのままトーストにするので、
// ここが実質「操作の結果をユーザーに伝える文言」になる。
// 開発者向けの診断ログ (シェーダ/GPU/BVH/selftest) は英語のまま — D3D デバッグレイヤ出力や
// HRESULT と並ぶ場所で、grep 性と英語資料との突き合わせを優先する
MYE_STR(Log_ImportMkdirFail,  "import: could not create folder: %s",
                              "インポート: フォルダを作成できません: %s")
MYE_STR(Log_ImportCopyFail,   "import: copy failed: %s (%s)",
                              "インポート: コピーに失敗しました: %s (%s)")
MYE_STR(Log_ImportNotFolder,  "import: destination is not a folder: %s",
                              "インポート: 移動先がフォルダではありません: %s")
MYE_STR(Log_ImportNoSource,   "import: source not found: %s",
                              "インポート: 元のファイルが見つかりません: %s")
MYE_STR(Log_ImportSelf,       "import: cannot copy folder into itself: %s",
                              "インポート: フォルダを自分自身の中へはコピーできません: %s")
MYE_STR(Log_ImportDone,       "[import] %d file(s) -> %s (%d skipped, %d failed)",
                              "[import] %d 件を %s へ (スキップ %d / 失敗 %d)")
MYE_STR(Log_CreatedFolder,    "created folder: %s",         "フォルダを作成しました: %s")
MYE_STR(Log_MkdirFail,        "could not create folder: %s", "フォルダを作成できません: %s")
MYE_STR(Log_WriteSceneFail,   "could not write scene: %s",  "シーンを書き出せません: %s")
MYE_STR(Log_CreatedScene,     "created scene: %s",          "シーンを作成しました: %s")
MYE_STR(Log_WriteAnimFail,    "could not write animation: %s", "アニメーションを書き出せません: %s")
MYE_STR(Log_CreatedAnim,      "created animation clip: %s", "アニメーションクリップを作成しました: %s")
MYE_STR(Log_WriteMatFail,     "could not write material: %s", "マテリアルを書き出せません: %s")
MYE_STR(Log_CreatedMat,       "created material: %s",       "マテリアルを作成しました: %s")
MYE_STR(Log_WriteSoundFail,   "could not write sound: %s",  "サウンドを書き出せません: %s")
MYE_STR(Log_CreatedSound,     "created sound: %s",          "サウンドを作成しました: %s")
MYE_STR(Log_WriteActorFail,   "could not write actor: %s",  "アクターを書き出せません: %s")
MYE_STR(Log_CreatedActor,     "created actor: %s",          "アクターを作成しました: %s")
MYE_STR(Log_WriteMixerFail,   "could not write mixer: %s",  "ミキサーを書き出せません: %s")
MYE_STR(Log_CreatedMixer,     "created mixer: %s",          "ミキサーを作成しました: %s")
MYE_STR(Log_ScriptExists,     "script already exists: %s",  "スクリプトは既に存在します: %s")
MYE_STR(Log_WriteScriptFail,  "could not write script: %s", "スクリプトを書き出せません: %s")
MYE_STR(Log_CreatedCpp,       "created C++ script: %s",     "C++ スクリプトを作成しました: %s")
MYE_STR(Log_HintRebuildCpp,   "edit it, then click 'Rebuild Scripts' in the Assets panel to compile + hot-reload.",
                              "編集したら、アセットパネルの「スクリプトを再ビルド」でコンパイル + ホットリロードされます。")
MYE_STR(Log_CsExists,         "C# script already exists: %s", "C# スクリプトは既に存在します: %s")
MYE_STR(Log_WriteCsFail,      "could not write C# script: %s", "C# スクリプトを書き出せません: %s")
MYE_STR(Log_CreatedCs,        "created C# script: %s",      "C# スクリプトを作成しました: %s")
MYE_STR(Log_HintCompileCs,    "edit it, then click 'Compile C# Scripts' in the Assets panel to compile in-engine.",
                              "編集したら、アセットパネルの「C# をコンパイル」でエンジン内コンパイルされます。")
MYE_STR(Log_CsHostMissing,    "C# scripting host not available (.NET runtime not initialized)",
                              "C# スクリプトホストが使えません (.NET ランタイム未初期化)")
MYE_STR(Log_CsHostNotReady,   "C# scripting host not ready — check MyeScripting.dll / .NET 8 runtime",
                              "C# スクリプトホストが準備できていません — MyeScripting.dll / .NET 8 ランタイムを確認してください")
MYE_STR(Log_CsCompiling,      "compiling C# scripts (assets\\scripts\\*.cs) in-engine...",
                              "C# スクリプト (assets\\scripts\\*.cs) をエンジン内でコンパイルしています...")
MYE_STR(Log_ScriptAttached,   "attached script '%s'",       "スクリプト '%s' をアタッチしました")
MYE_STR(Log_ScriptDup,        "script '%s' is already attached to this entity",
                              "スクリプト '%s' は既にこのエンティティに付いています")
MYE_STR(Log_MatLoadFail,      "failed to load material: %s", "マテリアルを読み込めません: %s")
MYE_STR(Log_NoMeshRenderer,   "no MeshRenderer on target — drop the material onto a mesh object",
                              "対象に MeshRenderer がありません — マテリアルはメッシュを持つオブジェクトに落としてください")
MYE_STR(Log_Relocated,        "[assets] moved: %s -> %s",   "[assets] 移動しました: %s -> %s")
MYE_STR(Log_RelocateFail,     "[assets] relocate failed: %s -> %s (%s)",
                              "[assets] 移動に失敗しました: %s -> %s (%s)")
MYE_STR(Log_MetaMoveFail,     "[assets] failed to move .meta for %s (%s)",
                              "[assets] %s の .meta を移動できませんでした (%s)")
MYE_STR(Log_MoveSelf,         "[assets] cannot move folder into itself: %s",
                              "[assets] フォルダを自分自身の中へは移動できません: %s")
MYE_STR(Log_RenameInvalid,    "[assets] rename: invalid name: %s",
                              "[assets] 名前の変更: 使えない名前です: %s")
MYE_STR(Log_DeletedToBin,     "[assets] moved to recycle bin: %s",
                              "[assets] ごみ箱へ移動しました: %s")
MYE_STR(Log_DeleteFail,       "[assets] delete failed: %s",
                              "[assets] 削除に失敗しました: %s")
MYE_STR(Log_Duplicated,       "[assets] duplicated: %s -> %s",
                              "[assets] 複製しました: %s -> %s")
MYE_STR(Log_UndoTargetGone,   "[assets] undo/redo skipped (file is gone): %s",
                              "[assets] 取り消し/やり直しをスキップしました (ファイルがありません): %s")
MYE_STR(Log_UndoDestBlocked,  "[assets] undo/redo skipped (destination already exists): %s",
                              "[assets] 取り消し/やり直しをスキップしました (移動先が既に存在します): %s")
MYE_STR(Log_PlaceNoSound,     "placed AudioSource but could not resolve a sound asset: %s",
                              "AudioSource は置きましたが、サウンドアセットを解決できませんでした: %s")
MYE_STR(Log_PlaceUnsupported, "cannot place asset (drag a prefab, model, image, or sound): %s",
                              "このアセットは配置できません (プレハブ / モデル / 画像 / サウンドをドラッグしてください): %s")
MYE_STR(Log_PlaceFail,        "failed to place asset: %s",  "アセットを配置できませんでした: %s")
MYE_STR(Log_WriteFail,        "could not write %s",         "%s を書き出せません")
MYE_STR(Log_PartLocked,       "'%s' is a part of a prefab — renaming, deleting or re-parenting it would break "
                              "FindPart() lookups. Edit the asset itself to change its structure",
                              "'%s' はプレハブの部位です — 名前の変更・削除・親子の付け替えは FindPart() の "
                              "参照を壊します。構造を変えるにはアセット側を編集してください")
MYE_STR(Log_BuildingCpp,      "building %zu C++ script(s) -> %s\\GameLogic.dll (%s)",
                              "C++ スクリプト %zu 件をビルドしています -> %s\\GameLogic.dll (%s)")
MYE_STR(Log_BatMissing,       "build_scripts.bat not found: %s",
                              "build_scripts.bat が見つかりません: %s")
MYE_STR(Log_BuildingGameLogic, "building GameLogic (%s)... hot reload applies on success",
                               "GameLogic (%s) をビルドしています... 成功するとホットリロードされます")

// ---- タイムライン / タイムトラベル (M52e) ----
MYE_STR(TT_NotPlaying,        "Time travel records only while Play is running.",
                              "タイムトラベルは再生中だけ記録します。")
MYE_STR(TT_Warming,           "starting the ring at the next tick...",
                              "次の tick からリングを開始します...")
MYE_STR(TT_RangeLine,         "ring: tick %llu - %llu   |   %d snapshots / %.1f MB (one every %d simulated ticks)",
                              "リング: tick %llu - %llu   |   スナップショット %d 枚 / %.1f MB (sim %d tick ごと)")
MYE_STR(TT_Scrubbing,         "Resuming here branches: the recorded future is kept as a branch.",
                              "ここから再開すると分岐します (記録済みの未来は分岐として残ります)。")
MYE_STR(TT_Resume,            "Branch and resume", "分岐して再開")
MYE_STR(TT_SeekOk,            "last seek: tick %llu OK (%llu ticks re-simulated, %.1f ms)",
                              "直前のシーク: tick %llu 一致 (%llu tick 再シム、%.1f ms)")
MYE_STR(TT_SeekMismatch,      "last seek: tick %llu HASH MISMATCH - state outside the snapshot "
                              "boundary moved (C# scripts?)",
                              "直前のシーク: tick %llu ハッシュ不一致 — 撮影対象の外にある状態が "
                              "動いています (C# スクリプト?)")
MYE_STR(TT_SeekFailed,        "last seek: failed (no snapshot old enough)",
                              "直前のシーク: 失敗しました (そこまで戻れるスナップショットがありません)")
MYE_STR(TT_CsharpNote,        "C# script state does not rewind - only the C++ sim lane is captured.",
                              "C# スクリプトの状態は巻き戻りません — 撮影対象は C++ の sim レーンだけです。")
MYE_STR(Tool_TipTimeTravel,   "rewind 30 ticks (time travel)", "30 tick 巻き戻す (タイムトラベル)")
// ---- 分岐レーン (M72c) ----
MYE_STR(TT_SectionLanes,      "Lanes###TTSecLanes", "レーン###TTSecLanes")
MYE_STR(TT_LaneLive,          "live", "ライブ")
MYE_STR(TT_LaneName,          "B%u @%llu", "B%u @%llu")
MYE_STR(TT_LaneColLane,       "lane", "レーン")
MYE_STR(TT_LaneColRange,      "range", "範囲")
MYE_STR(TT_LaneColDivergence, "diverges from live", "ライブとの乖離")
MYE_STR(TT_LaneColActions,    "actions", "操作")
MYE_STR(TT_LaneRange,         "[%llu, %llu)  %llu ticks", "[%llu, %llu)  %llu tick")
MYE_STR(TT_DivAt,             "tick %llu", "tick %llu")
MYE_STR(TT_DivNone,           "none (identical so far)", "なし (ここまで同一)")
MYE_STR(TT_Switch,            "Switch###TTSwitch", "切替###TTSwitch")
MYE_STR(TT_Delete,            "Delete###TTDelete", "削除###TTDelete")
MYE_STR(TT_SwitchHint,        "Restores that lane and re-simulates to the current tick. "
                              "The lane you leave is kept as a branch.",
                              "そのレーンを復元して現在の tick まで再シムします。"
                              "離れるレーンは分岐として残ります。")
MYE_STR(TT_NoBranches,        "No branches yet. Seek back and resume: the future you leave is kept as a branch.",
                              "分岐はまだありません。戻ってから再開すると、離れた未来が分岐として残ります。")
MYE_STR(TT_BranchNote,        "A branch whose fork tick falls off the ring is dropped. At most %d are kept.",
                              "fork tick がリングの外へ出た分岐は消えます。最大 %d 本。")
// ---- 分岐のゴースト (M72e) ----
MYE_STR(TT_LaneColGhost,      "ghost", "ゴースト")
MYE_STR(TT_GhostPending,      "baking...", "焼いています...")
MYE_STR(TT_GhostMismatch,     "HASH MISMATCH", "ハッシュ不一致")
MYE_STR(TT_GhostTruncated,    "up to tick %llu (%zu KB, budget)", "tick %llu まで (%zu KB、予算)")
MYE_STR(TT_GhostOk,           "%zu moving (%zu KB)", "動く物 %zu (%zu KB)")
// ---- 入力の上書き (M72f) ----
// ---- フィールド差分 (M72g) ----
MYE_STR(TT_Diff,              "Diff###TTDiff", "差分###TTDiff")
MYE_STR(TT_DiffHint,          "Re-simulate both lanes to tick %llu (the first diverging tick), dump every hashed "
                              "field, and list the ones that differ. The live lane is restored afterwards.",
                              "両レーンを tick %llu (最初に乖離した tick) まで再シムして、ハッシュ対象の全フィールドを"
                              "ダンプし、違うものを並べます。終わるとライブは元に戻ります。")
MYE_STR(TT_DiffHeader,        "live vs B%u at tick %llu: %llu field(s) differ (%llu rollup rows), %.1f ms",
                              "ライブ vs B%u (tick %llu): %llu フィールドが違う (まとめ行 %llu)、%.1f ms")
MYE_STR(TT_DiffFailed,        "field diff failed - no restorable snapshot on one of the lanes",
                              "差分に失敗しました — どちらかのレーンに戻れるスナップショットがありません")
MYE_STR(TT_DiffNotRestored,   "the live lane could NOT be restored after the diff - seek manually",
                              "差分の後にライブへ戻せませんでした — 手でシークしてください")
MYE_STR(TT_DiffStructure,     "the entity / component structure differs - only the first mismatch is listed",
                              "エンティティ / コンポーネントの構造が違います — 最初の食い違いだけ出しています")
MYE_STR(TT_DiffNone,          "no leaf field differs at this tick", "この tick では違うフィールドがありません")
MYE_STR(TT_DiffColEntity,     "entity", "エンティティ")
MYE_STR(TT_DiffColField,      "component.field", "コンポーネント.フィールド")
MYE_STR(TT_DiffColLive,       "live", "ライブ")
MYE_STR(TT_DiffColBranch,     "branch", "分岐")
MYE_STR(TT_DiffMore,          "... and %llu more", "... 他 %llu 件")
MYE_STR(TT_OvrTitle,          "Input overrides (live lane)###TTSecOvr", "入力の上書き (ライブレーン)###TTSecOvr")
MYE_STR(TT_OvrNoActions,      "No actions or axes are defined (assets\\input\\actions.json).",
                              "アクションも軸も定義されていません (assets\\input\\actions.json)。")
MYE_STR(TT_OvrLane,           "lane", "レーン")
MYE_STR(TT_OvrFrom,           "from", "開始")
MYE_STR(TT_OvrFromHint,       "Tick at which the hold starts. -1 = the current tick when you press Hold.",
                              "押し始める tick。-1 = 「押す」を押した時点の現在 tick。")
MYE_STR(TT_OvrTicks,          "ticks", "tick 数")
MYE_STR(TT_OvrAdd,            "Hold###TTOvrAdd", "押す###TTOvrAdd")
MYE_STR(TT_OvrRow,            "%s   lane %u   [%llu, %llu)", "%s   レーン %u   [%llu, %llu)")
MYE_STR(TT_OvrNone,           "none", "なし")
MYE_STR(TT_OvrClear,          "Clear all###TTOvrClear", "全部消す###TTOvrClear")
MYE_STR(TT_OvrHint,           "Applied when those ticks run on the live lane (again after switching lanes) and "
                              "recorded into the ring like any input, so seeks replay them.",
                              "ライブレーンでその tick が走るときに効きます (レーンを切り替えた後も)。"
                              "普通の入力と同じくリングに記録されるので、シークでも再現します。")
// ---- タイムラインのホールドと帯 (M73) ----
MYE_STR(TT_StatePlaying,      "playing", "再生中")
MYE_STR(TT_StateHeld,         "paused at tick %llu", "tick %llu で停止中")
MYE_STR(TT_StateScrubbing,    "stopped at tick %llu (in the past)", "tick %llu で停止中 (過去)")
MYE_STR(TT_Timecode,          "tick %llu   %s", "tick %llu   %s")
MYE_STR(TT_StripHint,         "tick %llu   %s\nclick / drag: seek     wheel: -1 / +1 tick     Shift+wheel: -30 / +30",
                              "tick %llu   %s\nクリック / ドラッグ: シーク     ホイール: -1 / +1 tick     Shift+ホイール: -30 / +30")
MYE_STR(TT_RowInput,          "input", "入力")
MYE_STR(TT_RowOverride,       "override", "上書き")
MYE_STR(TT_SectionDiff,       "Field diff###TTSecDiff", "フィールド差分###TTSecDiff")
MYE_STR(TT_TipFirst,          "to the start of the ring", "リングの先頭へ")
MYE_STR(TT_TipLast,           "to the live end", "ライブの末尾へ")
MYE_STR(TT_TipFork,           "seek to the fork tick", "分岐点の tick へシーク")
MYE_STR(TT_TipDivergence,     "seek to the first diverging tick", "最初に乖離した tick へシーク")

// ---- ネットワーク (M52i) ----
MYE_STR(Win_Net,              "Network###Net", "ネットワーク###Net")
MYE_STR(Net_Inactive,         "No net session. Launch with --net-host PORT, --net-join HOST:PORT or --net-connect HOST:PORT.",
                              "ネットセッションはありません。--net-host PORT / --net-join HOST:PORT / --net-connect HOST:PORT で起動してください。")
MYE_STR(Net_Connecting,       "connecting...", "接続中...")
MYE_STR(Net_Role,             "role: %s   lane %u of %u   input delay %u ticks",
                              "役: %s   レーン %u / %u   入力遅延 %u tick")
MYE_STR(Net_RoleHost,         "host", "ホスト")
MYE_STR(Net_RoleJoin,         "join", "参加")
MYE_STR(Net_Ping,             "ping %.0f ms   (piggybacked: includes the peer frame time)",
                              "ping %.0f ms   (ピギーバック計測なので相手のフレーム時間を含みます)")
MYE_STR(Net_Rollback,         "rollback: %llu times / %llu re-simulated ticks / max depth %llu",
                              "ロールバック: %llu 回 / 再シム %llu tick / 最大 %llu tick")
MYE_STR(Net_Predicted,        "predicted ticks: %llu   (now %u ticks ahead of the confirmed frontier)",
                              "予測実行した tick: %llu   (確定点より %u tick 先行中)")
MYE_STR(Net_RollbackOff,      "rollback is off (--net-no-rollback): the sim stalls until every lane arrives.",
                              "ロールバックは無効です (--net-no-rollback)。全レーンがそろうまで sim が止まります。")
MYE_STR(Net_Confirmed,        "confirmed through tick %llu   local %016llX / peer %016llX (tick %llu)",
                              "tick %llu まで確定   自分 %016llX / 相手 %016llX (tick %llu)")
MYE_STR(Net_Packets,          "packets: sent %llu / recv %llu / dropped %llu   stalls %llu (%.0f ms)",
                              "パケット: 送信 %llu / 受信 %llu / 破棄 %llu   stall %llu 回 (%.0f ms)")
MYE_STR(Net_Desync,           "DESYNC at tick %llu - a bundle was written to crash\\desync_<tick>_p<lane>\\.",
                              "tick %llu で DESYNC — crash\\desync_<tick>_p<lane>\\ にバンドルを出力しました。")
MYE_STR(Net_HashNote,         "World hashes are exchanged every 8 confirmed ticks; a mismatch halts the session.",
                              "確定 tick 8 個ごとにワールドハッシュを交換します。食い違うとセッションを停止します。")

// 専用サーバ (M81i)
MYE_STR(Net_ConnectHeader,    "Connect to a dedicated server (opens a client editor)",
                              "専用サーバへ接続 (クライアントのエディタを別に起動します)")
MYE_STR(Net_ConnectHost,      "HOST:PORT###NetConnectHost", "接続先 HOST:PORT###NetConnectHost")
MYE_STR(Net_ConnectSession,   "player session ID (optional)###NetConnectSession",
                              "player session ID (省略可)###NetConnectSession")
MYE_STR(Net_ConnectButton,    "Connect###NetConnectButton", "接続###NetConnectButton")
MYE_STR(Net_ConnectLaunched,  "Started a client editor. Look at its Network window.",
                              "クライアントのエディタを起動しました。状態はそちらのネットワーク窓に出ます。")
MYE_STR(Net_ConnectFailed,    "Could not start: check HOST:PORT / player session ID (no spaces or quotes) and the log.",
                              "起動できません。HOST:PORT / player session ID (空白と引用符は不可) とログを確認してください。")
MYE_STR(Net_ConnectNote,      "The handshake checks that both sides run the same build, game and content. A mismatch is rejected.",
                              "ハンドシェイクで、ビルド・ゲーム・コンテンツが同じかを照合します。食い違うと拒否されます。")
MYE_STR(Net_RoleServerClient, "dedicated server client", "専用サーバのクライアント")
MYE_STR(Net_PlayerId,         "playerId %llu   (assigned by the server; use it to reconnect)",
                              "playerId %llu   (サーバが割り当てた値。再接続の主張に使います)")
MYE_STR(Net_LaneRow,          "lane %u%s: %s   playerId %llu", "レーン %u%s: %s   playerId %llu")
MYE_STR(Net_LaneYou,          " (you)", " (自分)")
MYE_STR(Net_LaneEmpty,        "empty", "空き")
MYE_STR(Net_LaneConnected,    "connected", "接続中")
MYE_STR(Net_LaneReserved,     "reserved", "予約中")
MYE_STR(Net_ServerTicks,      "confirmed through tick %llu   %u ticks ahead   arrival margin %.1f ms   ping %.0f ms",
                              "tick %llu まで確定   先行 %u tick   到着余裕 %.1f ms   ping %.0f ms")
MYE_STR(Net_ServerSync,       "resyncs: %llu   desyncs: %llu", "再同期: %llu 回   desync: %llu 回")
MYE_STR(Net_ServerDesyncNote, "DESYNC detected: a bundle was written to crash\\ and the client resynced from the server.",
                              "DESYNC を検出しました。crash\\ にバンドルを出力し、サーバから再同期しました。")

// ---- 地形 (M58) ----
MYE_STR(Terrain_AssetType,    "Terrain",             "地形")

// ---- 地形ブラシ (M58f) ----
// ### の右辺は両言語一致 + テーブル内で一意 (規則 10)。ツールバーとブラシ設定の
// ウィジェットは言語切替で ImGui の状態を失わないよう全部 ID を明示する
MYE_STR(Terrain_Brush,        "Terrain Brush###Terrain_Brush", "地形ブラシ###Terrain_Brush")
MYE_STR(Terrain_ModeRaise,    "Raise###Terrain_ModeRaise",     "上げ下げ###Terrain_ModeRaise")
MYE_STR(Terrain_ModeSmooth,   "Smooth###Terrain_ModeSmooth",   "平滑化###Terrain_ModeSmooth")
MYE_STR(Terrain_ModePaint,    "Paint###Terrain_ModePaint",     "塗り###Terrain_ModePaint")
MYE_STR(Terrain_ModeLower,    "Dig###Terrain_ModeLower",       "掘る###Terrain_ModeLower")
MYE_STR(Terrain_ModeFlatten,  "Flatten###Terrain_ModeFlatten", "平坦化###Terrain_ModeFlatten")
MYE_STR(Terrain_ModeNoise,    "Noise###Terrain_ModeNoise",     "ノイズ###Terrain_ModeNoise")
MYE_STR(Terrain_ModeTerrace,  "Terrace###Terrain_ModeTerrace", "段々###Terrain_ModeTerrace")
MYE_STR(Terrain_NoiseScale,   "Noise size###Terrain_NoiseScale", "ノイズの大きさ###Terrain_NoiseScale")
MYE_STR(Terrain_TerraceStep,  "Step height###Terrain_TerraceStep", "段の高さ###Terrain_TerraceStep")
MYE_STR(Terrain_Radius,       "Radius###Terrain_Radius",       "半径###Terrain_Radius")
MYE_STR(Terrain_Strength,     "Strength###Terrain_Strength",   "強さ###Terrain_Strength")
MYE_STR(Terrain_Layer,        "Layer###Terrain_Layer",         "レイヤ###Terrain_Layer")
MYE_STR(Terrain_NoTarget,     "No terrain in the scene - add a Terrain component first.",
                              "シーンに地形がありません。先に Terrain コンポーネントを追加してください。")
MYE_STR(Terrain_Hint,         "drag: paint   Ctrl: swap raise/dig   Shift: smooth",
                              "ドラッグ: 塗る   Ctrl: 上げ/掘り反転   Shift: 平滑化")
MYE_STR(Insp_TerrainSourceMissing, "Missing terrain asset: %s",
                                    "地形アセットが見つかりません: %s")
MYE_STR(Insp_TerrainSourceTooLong, "Path too long (max 63 bytes): %s",
                                    "パスが長すぎます (最大 63 バイト): %s")
MYE_STR(Terrain_SaveFail,     "Could not write the terrain edit sidecar: %s",
                              "地形の編集サイドカーを書き出せませんでした: %s")
MYE_STR(Terrain_UndoStale,    "The terrain changed since this stroke was recorded - undo skipped: %s",
                              "記録時から地形が変わっています。この取り消しは適用できません: %s")

// ---- 物理マテリアル (M59a1) ----
MYE_STR(Asset_PhysMat,        "Physics Material",    "物理マテリアル")
MYE_STR(Log_WritePhysMatFail, "could not write physics material: %s",
                              "物理マテリアルを書き出せません: %s")
MYE_STR(Log_CreatedPhysMat,   "created physics material: %s",
                              "物理マテリアルを作成しました: %s")
// ---- ナビのエリアのフィルタ (M84c) ----
MYE_STR(Asset_NavFilter,      "NavMesh Area Filter", "ナビのエリアフィルタ")
MYE_STR(Log_WriteNavFilterFail, "could not write navigation area filter: %s",
                              "エリアフィルタを書き出せません: %s")
MYE_STR(Log_CreatedNavFilter, "created navigation area filter: %s",
                              "エリアフィルタを作成しました: %s")
MYE_STR(Insp_NavFilterFailed, "(navigation area filter parse failed)",
                              "(エリアフィルタの読み込みに失敗)")
MYE_STR(Insp_NavFilterHint,   "Agents and queries that use this filter take these costs instead of the surface's. Areas that are not overridden keep the surface's cost; excluded areas are never walked.",
                              "このフィルタを使う Agent とクエリだけ、Surface のエリアのコストをこの値で上書きします。上書きしないエリアは Surface のコストのまま、「通らない」エリアは歩きません")
MYE_STR(Insp_NavFilterColArea, "Area###area",        "エリア###area")
MYE_STR(Insp_NavFilterColOverride, "Override###override", "上書き###override")
MYE_STR(Insp_NavFilterColCost, "Cost###cost",        "コスト###cost")
MYE_STR(Insp_NavFilterColExclude, "Exclude###exclude", "通らない###exclude")
// ---- ビヘイビアツリー (M85) ----
MYE_STR(Asset_BehaviorTree,   "Behavior Tree",       "ビヘイビアツリー")
MYE_STR(Asset_Blackboard,     "Blackboard",          "ブラックボード")
MYE_STR(Log_WriteBehaviorTreeFail, "could not write behavior tree: %s",
                              "ビヘイビアツリーを書き出せません: %s")
MYE_STR(Log_CreatedBehaviorTree, "created behavior tree: %s",
                              "ビヘイビアツリーを作成しました: %s")
MYE_STR(Log_WriteBlackboardFail, "could not write blackboard: %s",
                              "ブラックボードを書き出せません: %s")
MYE_STR(Log_CreatedBlackboard, "created blackboard: %s",
                              "ブラックボードを作成しました: %s")
MYE_STR(Insp_BtNoTree,        "(no behavior tree assigned)", "(ビヘイビアツリーが未設定です)")
MYE_STR(Insp_BtAssetMissing,  "The tree or its blackboard is not registered (the file is missing or failed to load).",
                              "木またはそのブラックボードが登録されていません (ファイルが無いか、読み込みに失敗しました)")
MYE_STR(Insp_BtAgentBrain,    "AgentBrain on the same entity also writes CharacterController.moveInput. A behavior tree moves the entity only through NavMeshAgent; remove one of the two.",
                              "同じエンティティの AgentBrain も CharacterController.moveInput を書きます。ビヘイビアツリーは NavMeshAgent 経由でだけ動かすので、どちらかを外してください")
MYE_STR(Insp_BtCSharp,        "This tree contains a C# task, so it is outside the determinism guarantee. The C# task fails while recording or verifying a replay, in network play, and during a rewind re-simulation.",
                              "この木は C# のタスクを含むので決定論の保証外です。リプレイの記録・検証中、ネット対戦中、巻き戻しの再シミュレーション中は C# タスクが Failure になります")
MYE_STR(Insp_PatrolPoints,    "Points", "点")
MYE_STR(Insp_PatrolNoPoints,  "(no points: a Patrol task using this route fails)", "(点がありません。このルートを使う Patrol タスクは Failure になります)")
MYE_STR(Insp_PatrolAdd,       "Add point###patrol_add", "点を追加###patrol_add")
MYE_STR(Insp_PatrolFull,      "(up to 32 points)", "(点は 32 個まで)")
MYE_STR(Insp_PatrolWait,      "wait (ticks)", "待ち (tick)")
MYE_STR(Insp_PatrolUp,        "Up", "上へ")
MYE_STR(Insp_PatrolDown,      "Down", "下へ")
MYE_STR(Insp_PatrolRemove,    "Remove", "削除")
MYE_STR(Insp_PatrolHint,      "Select this entity in the Scene view, click a point, then drag it. The route moves with this entity.", "シーンビューでこのエンティティを選び、点をクリックしてドラッグすると動かせます。ルートはこのエンティティと一緒に動きます")
MYE_STR(Insp_BtEntityKeysHint, "bbEntityKey / bbEntityValue: when the tree starts (or restarts), each key is set to the entity of the same number. Empty rows and empty entities are skipped.", "bbEntityKey / bbEntityValue: 木を始める (やり直す) ときに、同じ番号のキーへエンティティを入れます。空の行・空のエンティティは飛ばします")
MYE_STR(Insp_BtEntityKeyNone, "(none)", "(なし)")
MYE_STR(Insp_BtEntityKeyMissing, "%s (not an Entity key of the blackboard)", "%s (ブラックボードの Entity キーにありません)")
MYE_STR(Insp_BtEntityKeyNoBoard, "(the tree has no blackboard)", "(木がブラックボードを使っていません)")
// ---- BT エディタ窓 (M85h) ----
MYE_STR(Win_BehaviorTree,     "Behavior Tree###BehaviorTree", "ビヘイビアツリー###BehaviorTree")
MYE_STR(Bt_NothingOpen,       "No behavior tree is open. Double-click a .bt.json in the Assets window, or choose one with Open.", ".bt.json をアセットウィンドウでダブルクリックするか、「開く」で選んでください。ビヘイビアツリーが開いていません")
MYE_STR(Bt_Open,              "Open###bt_open", "開く###bt_open")
MYE_STR(Bt_NoLibrary,         "(the behavior tree library is not available)", "(ビヘイビアツリーのライブラリがありません)")
MYE_STR(Bt_Unsaved,           "* unsaved", "* 未保存")
MYE_STR(Bt_AutoLayout,        "Auto layout###bt_layout", "整列###bt_layout")
MYE_STR(Bt_FitView,           "Fit view###bt_fit", "全体を表示###bt_fit")
MYE_STR(Bt_Saved,             "Saved: %s", "保存しました: %s")
MYE_STR(Bt_SaveBlockedChildren, "Cannot save: node %d has a wrong number of children (SimpleParallel needs exactly 2).", "保存できません: ノード %d の子の数が合っていません (SimpleParallel は子がちょうど 2 つ必要です)")
MYE_STR(Bt_SaveBlockedStructure, "Cannot save: the tree is not valid (a loop, or a node nested too deep).", "保存できません: 木として成り立っていません (循環、または深すぎる入れ子)")
MYE_STR(Bt_SaveFailed,        "Could not write the file (see Console). The file on disk is unchanged.", "ファイルへ書けませんでした (コンソールを確認)。ディスクのファイルは変わっていません")
MYE_STR(Bt_LoadFailed,        "Could not load the behavior tree: %s", "ビヘイビアツリーを読み込めませんでした: %s")
MYE_STR(Bt_ExternalChange,    "The file was changed outside this window. Saving overwrites it.", "このウィンドウの外でファイルが変更されました。保存すると上書きします")
MYE_STR(Bt_Palette,           "Nodes", "ノード")
MYE_STR(Bt_PaletteHint,       "Click to add at the center of the canvas, or drag onto it.", "クリックでキャンバスの中央へ追加、キャンバスへドラッグでその位置へ追加します")
MYE_STR(Bt_CatComposite,      "Composite", "コンポジット")
MYE_STR(Bt_CatTask,           "Task", "タスク")
MYE_STR(Bt_CatAi,             "AI", "AI")
MYE_STR(Bt_CatGameplay,       "Gameplay", "ゲームプレイ")
MYE_STR(Bt_CatTree,           "Tree", "ツリー")
MYE_STR(Bt_ChildrenRange,     "children: %d to %d", "子: %d 〜 %d 個")
MYE_STR(Bt_ChildrenAny,       "children: any number", "子: 何個でも")
MYE_STR(Bt_ChildrenNone,      "children: none", "子: なし")
// BT の識別子の表示名 (BtDisplayNames.cpp)。英語は識別子そのまま、日本語は「日本語名 (識別子)」の形にする
// (BtShortName が " (" の前を短い名前として切り出す)。ファイルに保存する識別子は変えない
MYE_STR(BtName_Selector,       "Selector", "選択 (Selector)")
MYE_STR(BtName_Sequence,       "Sequence", "順に実行 (Sequence)")
MYE_STR(BtName_SimpleParallel, "SimpleParallel", "並行 (SimpleParallel)")
MYE_STR(BtName_Wait,           "Wait", "待機 (Wait)")
MYE_STR(BtName_MoveTo,         "MoveTo", "移動 (MoveTo)")
MYE_STR(BtName_RotateTo,       "RotateTo", "向きを変える (RotateTo)")
MYE_STR(BtName_SetBlackboard,  "SetBlackboard", "BB に書く (SetBlackboard)")
MYE_STR(BtName_ClearBlackboard, "ClearBlackboard", "BB を消す (ClearBlackboard)")
MYE_STR(BtName_FindRandomPoint, "FindRandomPoint", "ランダムな地点 (FindRandomPoint)")
MYE_STR(BtName_FindNearestTarget, "FindNearestTarget", "最寄りの対象 (FindNearestTarget)")
MYE_STR(BtName_SearchArea,     "SearchArea", "周辺を捜索 (SearchArea)")
MYE_STR(BtName_FindTarget,     "FindTarget", "対象を探す (FindTarget)")
MYE_STR(BtName_SendEvent,      "SendEvent", "イベント送信 (SendEvent)")
MYE_STR(BtName_PlayAnimation,  "PlayAnimation", "アニメ再生 (PlayAnimation)")
MYE_STR(BtName_SubTree,        "SubTree", "サブツリー (SubTree)")
MYE_STR(BtName_Patrol,         "Patrol", "巡回 (Patrol)")
MYE_STR(BtName_CppTask,        "CppTask", "C++ タスク (CppTask)")
MYE_STR(BtName_CsTask,         "CsTask", "C# タスク (CsTask)")
MYE_STR(BtName_BlackboardCondition, "BlackboardCondition", "BB 条件 (BlackboardCondition)")
MYE_STR(BtName_Invert,         "Invert", "反転 (Invert)")
MYE_STR(BtName_Cooldown,       "Cooldown", "クールダウン (Cooldown)")
MYE_STR(BtName_Repeat,         "Repeat", "繰り返し (Repeat)")
MYE_STR(BtName_Timeout,        "Timeout", "時間制限 (Timeout)")
MYE_STR(BtName_finishMode,     "finishMode", "終わり方 (finishMode)")
MYE_STR(BtName_ticks,          "ticks", "tick 数 (ticks)")
MYE_STR(BtName_randomDeviation, "randomDeviation", "ばらつき (randomDeviation)")
MYE_STR(BtName_acceptanceRadius, "acceptanceRadius", "到着半径 (acceptanceRadius)")
MYE_STR(BtName_observeTarget,  "observeTarget", "対象を追い続ける (observeTarget)")
MYE_STR(BtName_failOnStuck,    "failOnStuck", "詰まったら失敗 (failOnStuck)")
MYE_STR(BtName_navFilter,      "navFilter", "ナビフィルタ (navFilter)")
MYE_STR(BtName_angularSpeedDeg, "angularSpeedDeg", "回転速度 度/秒 (angularSpeedDeg)")
MYE_STR(BtName_toleranceDeg,   "toleranceDeg", "許容角度 度 (toleranceDeg)")
MYE_STR(BtName_source,         "source", "値の元 (source)")
MYE_STR(BtName_boolValue,      "boolValue", "真偽値 (boolValue)")
MYE_STR(BtName_intValue,       "intValue", "整数値 (intValue)")
MYE_STR(BtName_floatValue,     "floatValue", "小数値 (floatValue)")
MYE_STR(BtName_vector,         "vector", "ベクトル (vector)")
MYE_STR(BtName_radius,         "radius", "半径 (radius)")
MYE_STR(BtName_sight,          "sight", "視覚 (sight)")
MYE_STR(BtName_hearing,        "hearing", "聴覚 (hearing)")
MYE_STR(BtName_damage,         "damage", "ダメージ (damage)")
MYE_STR(BtName_touch,          "touch", "接触 (touch)")
MYE_STR(BtName_currentlySensedOnly, "currentlySensedOnly", "今感じている対象だけ (currentlySensedOnly)")
MYE_STR(BtName_usePrediction,  "usePrediction", "予測位置を使う (usePrediction)")
MYE_STR(BtName_pointCount,     "pointCount", "点の数 (pointCount)")
MYE_STR(BtName_enemies,        "enemies", "敵 (enemies)")
MYE_STR(BtName_neutrals,       "neutrals", "中立 (neutrals)")
MYE_STR(BtName_friendlies,     "friendlies", "味方 (friendlies)")
MYE_STR(BtName_tagMask,        "tagMask", "タグ条件 (tagMask)")
MYE_STR(BtName_eventName,      "eventName", "イベント名 (eventName)")
MYE_STR(BtName_target,         "target", "対象 (target)")
MYE_STR(BtName_state,          "state", "ステート (state)")
MYE_STR(BtName_durationTicks,  "durationTicks", "遷移 tick 数 (durationTicks)")
MYE_STR(BtName_waitForEnd,     "waitForEnd", "終わるまで待つ (waitForEnd)")
MYE_STR(BtName_tree,           "tree", "ツリー (tree)")
MYE_STR(BtName_task,           "task", "タスク (task)")
MYE_STR(BtName_class,          "class", "クラス (class)")
MYE_STR(BtName_query,          "query", "条件 (query)")
MYE_STR(BtName_abort,          "abort", "中止 (abort)")
MYE_STR(BtName_count,          "count", "回数 (count)")
MYE_STR(BtName_route,          "route", "ルート (route)")
MYE_STR(BtName_center,         "center", "中心 (center)")
MYE_STR(BtName_result,         "result", "結果 (result)")
MYE_STR(BtName_position,       "position", "位置 (position)")
MYE_STR(BtName_origin,         "origin", "起点 (origin)")
MYE_STR(BtName_endTarget,      "endTarget", "見つけたら終わる対象 (endTarget)")
MYE_STR(BtName_key,            "key", "キー (key)")
MYE_STR(BtName_sourceKey,      "sourceKey", "元のキー (sourceKey)")
MYE_STR(BtName_Immediate,      "Immediate", "すぐ終える (Immediate)")
MYE_STR(BtName_Delayed,        "Delayed", "背景を待つ (Delayed)")
MYE_STR(BtName_Constant,       "Constant", "定数 (Constant)")
MYE_STR(BtName_Self,           "Self", "自分 (Self)")
MYE_STR(BtName_Copy,           "Copy", "コピー (Copy)")
MYE_STR(BtName_All,            "All", "全員 (All)")
MYE_STR(BtName_Entity,         "Entity", "エンティティ (Entity)")
MYE_STR(BtName_IsSet,          "IsSet", "設定あり (IsSet)")
MYE_STR(BtName_IsNotSet,       "IsNotSet", "未設定 (IsNotSet)")
MYE_STR(BtName_Equal,          "Equal", "等しい (Equal)")
MYE_STR(BtName_NotEqual,       "NotEqual", "等しくない (NotEqual)")
MYE_STR(BtName_Less,           "Less", "より小さい (Less)")
MYE_STR(BtName_LessEqual,      "LessEqual", "以下 (LessEqual)")
MYE_STR(BtName_Greater,        "Greater", "より大きい (Greater)")
MYE_STR(BtName_GreaterEqual,   "GreaterEqual", "以上 (GreaterEqual)")
MYE_STR(BtName_None,           "None", "なし (None)")
MYE_STR(BtName_LowerPriority,  "LowerPriority", "低優先を止める (LowerPriority)")
MYE_STR(BtName_Both,           "Both", "両方 (Both)")
MYE_STR(Bt_Blackboard,        "Blackboard###bt_bb", "ブラックボード###bt_bb")
MYE_STR(Bt_BlackboardNone,    "(none)", "(なし)")
MYE_STR(Bt_BlackboardMissing, "%016llx (not registered)", "%016llx (未登録)")
MYE_STR(Bt_TreeInfo,          "Nodes: %d   Root: #%d", "ノード: %d 個   根: #%d")
MYE_STR(Bt_NoRoot,            "Nodes: %d   Root: (none)", "ノード: %d 個   根: なし")
MYE_STR(Bt_ParentInfo,        "Parent: #%d (child %d)", "親: #%d (%d 番目の子)")
MYE_STR(Bt_NoParent,          "(no parent)", "(親なし)")
MYE_STR(Bt_Disconnect,        "Disconnect from parent###bt_disconnect", "親から切り離す###bt_disconnect")
MYE_STR(Bt_SetRoot,           "Set as root###bt_setroot", "根にする###bt_setroot")
MYE_STR(Bt_DeleteKeep,        "Delete (keep children)###bt_delkeep", "削除 (子は残す)###bt_delkeep")
MYE_STR(Bt_DeleteAll,         "Delete with children###bt_delall", "子ごと削除###bt_delall")
MYE_STR(Bt_Keys,              "Blackboard keys", "ブラックボードのキー")
MYE_STR(Bt_KeyNone,           "(none)", "(未指定)")
MYE_STR(Bt_KeyMissing,        "%s (not in the blackboard)", "%s (ブラックボードにありません)")
MYE_STR(Bt_NoBoardForKeys,    "Choose a blackboard in the tree settings to pick keys.", "キーを選ぶには、木の設定でブラックボードを選んでください")
MYE_STR(Bt_Params,            "Parameters", "パラメータ")
MYE_STR(Bt_TaskFields,        "C++ task fields", "C++ タスクのフィールド")
MYE_STR(Bt_TaskMissing,       "not registered by GameLogic.dll; fails when run", "GameLogic.dll に登録されていません。実行時は Failure")
MYE_STR(Bt_TaskFieldFixed,    "not editable here", "ここでは編集できません")
MYE_STR(Bt_CsFields,          "C# task fields", "C# タスクのフィールド")
MYE_STR(Bt_CsNotFound,        "not found", "見つかりません")
MYE_STR(Bt_CsClassMissing,    "no [BtTask] class with this name in the C# scripts; fails when run", "C# スクリプトにこの名前の [BtTask] クラスがありません。実行時は Failure")
MYE_STR(Bt_Decorators,        "Decorators (evaluated from the top)", "Decorator (上から順に評価)")
MYE_STR(Bt_AddDecorator,      "Add decorator", "Decorator を追加")
MYE_STR(Bt_DecoratorNeedsKey, "Choose a blackboard that has keys first.", "先にキーを持つブラックボードを選んでください")
MYE_STR(Bt_DecoratorFull,     "(up to 8 decorators)", "(Decorator は 8 個まで)")
MYE_STR(Bt_Up,                "Up", "上へ")
MYE_STR(Bt_Down,              "Down", "下へ")
MYE_STR(Bt_Remove,            "Remove", "削除")
MYE_STR(Bt_AddNodeMenu,       "Add node", "ノードを追加")
MYE_STR(Bt_CanvasHint,        "Drag from a node's bottom dot onto another node to connect. Middle-drag (or Space + drag) pans, the wheel zooms. Delete removes the node (Shift: with its children). Ctrl+Z / Ctrl+Y undo / redo while this window is focused. Children run from left to right.", "ノードの下の点から別のノードへドラッグすると接続します。中ボタン (または Space + ドラッグ) で移動、ホイールで拡大縮小。Delete で削除 (Shift で子ごと)。このウィンドウにフォーカスがあるとき Ctrl+Z / Ctrl+Y で元に戻す / やり直す。子は左から右の順に実行します")
MYE_STR(Bt_ModalTitle,        "Unsaved Changes###BtUnsaved", "未保存の変更###BtUnsaved")
MYE_STR(Bt_ModalBody,         "'%s' has unsaved changes.", "'%s' に未保存の変更があります")
MYE_STR(Bt_ModalSave,         "Save and open###bt_modal_save", "保存して開く###bt_modal_save")
MYE_STR(Bt_ModalDiscard,      "Discard and open###bt_modal_discard", "捨てて開く###bt_modal_discard")
MYE_STR(Bt_Undo,              "Undo###bt_undo", "元に戻す###bt_undo")
MYE_STR(Bt_Redo,              "Redo###bt_redo", "やり直す###bt_redo")
MYE_STR(Bt_UndoTip,           "Ctrl+Z (while this window is focused)", "Ctrl+Z (このウィンドウにフォーカスがあるとき)")
MYE_STR(Bt_RedoTip,           "Ctrl+Y (while this window is focused)", "Ctrl+Y (このウィンドウにフォーカスがあるとき)")
MYE_STR(Bt_BoardUnsaved,      "* blackboard unsaved", "* ブラックボード未保存")
MYE_STR(Bt_SaveBoard,         "Save BB###bt_savebb", "BB を保存###bt_savebb")
MYE_STR(Bt_BoardSaved,        "Saved blackboard: %s", "ブラックボードを保存しました: %s")
MYE_STR(Bt_BoardSaveFailed,   "Could not write the blackboard file (see Console). The file on disk is unchanged.", "ブラックボードのファイルへ書けませんでした (コンソールを確認)。ディスクのファイルは変わっていません")
MYE_STR(Bt_NewBoard,          "New BB###bt_newbb", "新規 BB###bt_newbb")
MYE_STR(Bt_NewBoardTip,       "Creates a .bb.json next to this tree and uses it from this tree.", "この木の隣に .bb.json を作り、この木で使います")
MYE_STR(Bt_BoardPanel,        "Blackboard keys (edit)###bt_bbpanel", "ブラックボードのキーの編集###bt_bbpanel")
MYE_STR(Bt_BoardNoBoard,      "No blackboard is in use. Choose one above, or create a new one.", "ブラックボードを使っていません。上で選ぶか、新規に作ってください")
MYE_STR(Bt_AddKey,            "Add key###bt_addkey", "キーを追加###bt_addkey")
MYE_STR(Bt_KeyName,           "Name", "名前")
MYE_STR(Bt_KeyType,           "Type", "型")
MYE_STR(Bt_KeyInitial,        "Initial value", "初期値")
MYE_STR(Bt_KeyEntityNoInitial, "(An Entity key has no initial value here. Set it on the BehaviorTree component.)", "(Entity のキーはここでは初期値を持てません。BehaviorTree コンポーネントで設定します)")
MYE_STR(Bt_KeyEventName,      "Event name", "イベント名")
MYE_STR(Bt_KeyEventNameTip,   "An event with this name writes its payload to the key. Empty = none.", "この名前のイベントが届くと、その値をこのキーへ書きます。空 = なし")
MYE_STR(Bt_KeyRemoveTip,      "Nodes that use this key become unset. A decorator keeps the name and shows a problem.", "このキーを使うノードは未指定になります。Decorator は名前を残し、検査エラーが出ます")
MYE_STR(Bt_IssuesTitle,       "Problems: %d error(s), %d warning(s)", "検査: エラー %d 件、警告 %d 件")
MYE_STR(Bt_IssuesNone,        "No problems found.", "問題は見つかりませんでした")
MYE_STR(Bt_IssueJumpTip,      "Click to select the node.", "クリックでそのノードへ移動します")
MYE_STR(Bt_IssueDecoratorSlot, "decorator %d key", "Decorator %d のキー")
MYE_STR(Bt_IssueChildCount,   "%s #%d: wrong number of children", "%s #%d: 子の数が合っていません")
MYE_STR(Bt_IssueParallelMain, "%s #%d: the left child (#%d) must be a task", "%s #%d: 左の子 (#%d) がタスクではありません")
MYE_STR(Bt_IssueLowerPriority, "%s #%d: LowerPriority / Both only works under a Selector (it acts as Self)", "%s #%d: LowerPriority / Both は親が Selector のときだけ有効です (Self として動きます)")
MYE_STR(Bt_IssueSubTreeBoard, "%s #%d: the tree uses a different blackboard (it fails when run)", "%s #%d: 取り込む木のブラックボードが違います (実行時は Failure)")
MYE_STR(Bt_IssueSubTreeUnresolved, "%s #%d: no usable tree (not set, not registered, or it has no root)", "%s #%d: 取り込める木がありません (未指定・未登録・根なし)")
MYE_STR(Bt_IssueKeyUnset,     "%s #%d: %s is not set", "%s #%d: %s が未指定です")
MYE_STR(Bt_IssueKeyMissing,   "%s #%d: %s names a key that is not in the blackboard", "%s #%d: %s がブラックボードに無いキーを指しています")
MYE_STR(Bt_IssueKeyType,      "%s #%d: %s is a key whose type does not fit", "%s #%d: %s のキーの型がこの欄に合いません")
MYE_STR(Bt_IssueCSharp,       "%s #%d: contains a C# task (outside the determinism guarantee)", "%s #%d: C# のタスクを含みます (決定論の保証外)")
MYE_STR(Bt_IssueCsField,      "%s #%d: field '%s' is not a field of the C# class, or its value does not fit the type (not written when run)", "%s #%d: フィールド '%s' が C# のクラスに無いか、値が型に合いません (実行時は書かれません)")
MYE_STR(Bt_LiveLabel,         "Live", "ライブ")
MYE_STR(Bt_LiveRunning,       "running", "実行中")
MYE_STR(Bt_LiveStopped,       "not running (the live state shows during Play)", "動いていません (Play 中に実行状態が見えます)")
MYE_STR(Bt_LiveOtherTree,     "This entity runs a different tree than the one shown.", "表示中の木と違う木で動いているエンティティです")
MYE_STR(Bt_LiveOpenTree,      "Open its tree###bt_liveopen", "その木を開く###bt_liveopen")
MYE_STR(Bt_LiveInside,        "running inside", "中で実行中")
MYE_STR(Bt_LiveAbort,         "Abort", "Abort")
MYE_STR(Bt_LiveUnset,         "(unset)", "(未設定)")
MYE_STR(GateB_BehaviorTreeDirty, "the Behavior Tree window has unsaved changes", "ビヘイビアツリーウィンドウに未保存の変更があります")
MYE_STR(Log_WritePostShaderFail, "could not write post shader: %s",
                                  "ポストシェーダを書き出せません: %s")
MYE_STR(Log_CreatedPostShader,   "created post shader: %s",
                                  "ポストシェーダを作成しました: %s")
MYE_STR(Log_WriteComputeShaderFail, "could not write compute shader: %s",
                                     "コンピュートシェーダを書き出せません: %s")
MYE_STR(Log_CreatedComputeShader,   "created compute shader: %s",
                                     "コンピュートシェーダを作成しました: %s")
MYE_STR(Log_WriteFxStackFail,  "could not write effect stack: %s",
                               "エフェクトスタックを書き出せません: %s")
MYE_STR(Log_CreatedFxStack,    "created effect stack: %s",
                               "エフェクトスタックを作成しました: %s")
MYE_STR(Log_CreatedPostEffectSet, "created post effect set: %s (shader + stack)",
                                  "ポストエフェクトセットを作成しました: %s (シェーダ + スタック)")
MYE_STR(Log_ShaderStemConflict, "shader name '%s' already exists under assets (short names must be unique)",
                                  "シェーダ名 '%s' は assets 内に既にあります (短名は一意である必要があります)")
// ---- M79 サーフェスシェーダー (プロジェクト側) ----
MYE_STR(Asset_SurfaceShader,      "Surface Shader",      "サーフェスシェーダ")
MYE_STR(Log_WriteSurfaceShaderFail, "could not write surface shader: %s",
                                     "サーフェスシェーダを書き出せません: %s")
MYE_STR(Log_CreatedSurfaceShader,   "created surface shader: %s",
                                     "サーフェスシェーダを作成しました: %s")
MYE_STR(Insp_MatShader,           "shader",              "シェーダ")
MYE_STR(Insp_MatShaderFailed,     "shader error (%s): %s", "シェーダーエラー (%s): %s")
MYE_STR(Insp_MatProperties,       "Properties",          "プロパティ")
// M79 sub-06: サーフェスの視錐台余白 / 両面描画
MYE_STR(Insp_MatBoundsPadding,    "bounds padding (m)",  "境界の余白 (m)")
MYE_STR(Insp_MatDoubleSided,      "double sided",        "両面描画")
MYE_STR(Insp_TipBoundsPadding,
        "If vertex displacement pushes the shape outside the mesh bounds, add padding here "
        "(otherwise it disappears once the original bounds leave the camera frustum)",
        "頂点変位で形がメッシュの外へ出るなら余白を付ける "
        "(付けないと元の境界がカメラの外判定に触れた瞬間に消える)")
MYE_STR(Insp_PhysMatFailed,   "(physics material parse failed)",
                              "(物理マテリアルの読み込みに失敗)")
MYE_STR(Insp_PmDensity,       "Density (kg/m^3)",    "密度 (kg/m^3)")
MYE_STR(Insp_PmStaticFriction, "Static Friction",    "静止摩擦")
MYE_STR(Insp_PmDynamicFriction, "Dynamic Friction",  "動摩擦")
MYE_STR(Insp_PmRestitution,   "Restitution",         "反発係数")
MYE_STR(Insp_PmRollingResistance, "Rolling Resistance", "転がり抵抗")
MYE_STR(Insp_PmDragCoefficient, "Drag Coefficient (Cd)", "抗力係数 (Cd)")
MYE_STR(Insp_PmAdhesion,      "Adhesion (N)",        "粘着力 (N)")
// M76g: Deep-Modal の音響材質 4 フィールド (spec §4.2)。ν はランタイム未使用 (保持のみ)
MYE_STR(Insp_PmYoungsModulus, "Young's Modulus (Pa)", "ヤング率 (Pa)")
MYE_STR(Insp_PmPoissonRatio,  "Poisson's Ratio",     "ポアソン比")
MYE_STR(Insp_PmPoissonRatioTip, "Not used by the current runtime (FEM / reference material metadata only)",
                                "現行ランタイムは未使用 (FEM / 参照材質メタデータ用)")
MYE_STR(Insp_PmRayleighAlpha, "Rayleigh Alpha (mass, 1/s)", "レイリー減衰 α (質量項, 1/s)")
MYE_STR(Insp_PmRayleighBeta,  "Rayleigh Beta (stiffness, s)", "レイリー減衰 β (剛性項, s)")
MYE_STR(Insp_PhysMatNote,     "Applied when assigned to a collider.",
                              "コライダーに割り当てると適用されます。")
MYE_STR(Insp_PmOvFriction,    "Override Friction",   "摩擦を上書き")
// M75a: RectTransform の解決済み矩形 (基準キャンバス上、キャンバス単位)。読み取り専用
MYE_STR(Insp_UIResolvedRect,  "Rect: x %.1f  y %.1f  w %.1f  h %.1f", "矩形: x %.1f  y %.1f  w %.1f  h %.1f")
// M111d: アンカープリセットの修飾キーの説明と Set Native Size
MYE_STR(Insp_PresetHintShift,     "Shift: Also set pivot",    "Shift: ピボットも設定")
MYE_STR(Insp_PresetHintAlt,       "Alt: Also set position",   "Alt: 位置も設定")
MYE_STR(Insp_NativeSize,          "Set Native Size",          "ネイティブサイズ")
MYE_STR(Insp_NativeSizeNoTexture, "No texture to take the size from", "サイズを取る画像がありません")
MYE_STR(Insp_NativeSizePending,   "The texture is still loading",     "画像を読み込み中です")
MYE_STR(Insp_NativeSizeDriven,    "The size is set by the layout",    "サイズはレイアウトが決めています")
MYE_STR(Insp_UiNavVisualize,      "Visualize navigation",     "ナビゲーションを表示")
MYE_STR(Insp_UiNavVisualizeTip,   "Draws an arrow in the Scene view from every focusable UI element to where each arrow key moves the focus. Same switch as the Scene view's Nav toggle.",
                                  "上下左右キーでフォーカスが移る先を、フォーカスできる全 UI 要素からシーンビューに矢印で描きます。シーンビューの Nav と同じ切り替えです。")
// M111n: UIEvents (UI のイベント配線) の Inspector
MYE_STR(Insp_UIEventsHint,        "Sends a message to the target's script (OnMessage) when this element is clicked, changed or submitted.",
                                  "この要素がクリックされた・値が変わった・確定されたときに、呼び先のスクリプトへメッセージ (OnMessage) を送ります。")
MYE_STR(Insp_UIEventsEvent,       "Event",                      "イベント")
MYE_STR(Insp_UIEventsTarget,      "Target",                     "呼び先")
MYE_STR(Insp_UIEventsTargetSelf,  "(this element)",             "(この要素自身)")
MYE_STR(Insp_UIEventsMessage,     "Message",                    "メッセージ名")
MYE_STR(Insp_UIEventsValue,       "Value",                      "引数")
MYE_STR(Insp_UIEventsPick,        "Pick one of the messages the target's scripts declare with UI_MESSAGES",
                                  "呼び先のスクリプトが UI_MESSAGES で宣言したメッセージから選びます")
MYE_STR(Insp_UIEventsNoDeclared,  "(no UI_MESSAGES declared on the target)",
                                  "(呼び先に UI_MESSAGES の宣言が無い)")
MYE_STR(Insp_UIEventsAdd,         "Add event",                  "イベントを追加")
MYE_STR(Insp_UIEventsMax,         "An element has at most 4 events",
                                  "1 つの要素に付けられるイベントは 4 件までです")
MYE_STR(Insp_UIEventsRemove,      "Remove this event",          "このイベントを外す")
MYE_STR(Insp_UIEventsMulti,       "Select a single element to edit its events",
                                  "イベントを編集するには要素を 1 つだけ選んでください")
MYE_STR(Insp_UIEventsWarnEmptyMessage, "The message name is empty, so this event does nothing",
                                  "メッセージ名が空なので、このイベントは何もしません")
MYE_STR(Insp_UIEventsWarnNoReceiver, "The target has no script with OnMessage, so nothing receives the message",
                                  "呼び先に OnMessage を持つスクリプトが無いので、メッセージは誰にも届きません")
MYE_STR(Insp_UIEventsWarnUndeclared, "'%s' is not declared with UI_MESSAGES in the target's scripts (it is still delivered to OnMessage)",
                                  "'%s' は呼び先のスクリプトの UI_MESSAGES に宣言がありません (OnMessage には届きます)")
MYE_STR(Insp_UIEventsWarnNoValueWidget, "This element has no Toggle / Slider / Scrollbar / Scroll Rect / Dropdown / Input Field, so OnValueChanged never fires",
                                  "この要素には Toggle / Slider / Scrollbar / Scroll Rect / Dropdown / Input Field が無いので、OnValueChanged は起きません")
MYE_STR(Insp_UIEventsWarnNoInputField, "This element has no Input Field, so OnSubmit / OnEndEdit never fire",
                                  "この要素には Input Field が無いので、OnSubmit / OnEndEdit は起きません")
// M111 review-1: 文字のフォントが 0 のときのずれの注意 (UIInputField)
MYE_STR(Insp_InputFieldFontWarn,  "The text uses the default font",
                                  "文字が既定フォントです")
MYE_STR(Insp_InputFieldFontWarnTip, "The default font has no metrics table here, so mouse clicks will not line up with the glyphs. Assign a font asset to the Text and Placeholder UITextStyle.",
                                  "既定フォントに文字幅の表が無いので、マウスのクリック位置が字とずれます。Text と Placeholder の UITextStyle にフォントアセットを指定してください。")
// M75e: 自動レイアウトに上書きされている RectTransform の欄
MYE_STR(Insp_UIDrivenGroupPos,    "Position is set by the parent Layout Group",
                                  "位置は親の Layout Group が決めています")
MYE_STR(Insp_UIDrivenGroupWidth,  "Position and width are set by the parent Layout Group",
                                  "位置と幅は親の Layout Group が決めています")
MYE_STR(Insp_UIDrivenGroupHeight, "Position and height are set by the parent Layout Group",
                                  "位置と高さは親の Layout Group が決めています")
MYE_STR(Insp_UIDrivenGroupSize,   "Position and size are set by the parent Layout Group",
                                  "位置とサイズは親の Layout Group が決めています")
MYE_STR(Insp_UIDrivenFitter,      "Size is set by the Content Size Fitter",
                                  "サイズは Content Size Fitter が決めています")
// M75f: Slider の fillRect / handleRect (アンカーは value から導かれる)
MYE_STR(Insp_UIDrivenSlider,      "Anchors are set by the parent Slider",
                                  "アンカーは親の Slider が決めています")
// M75g: Scrollbar のつまみ / ScrollRect の中身 / Dropdown の一覧
MYE_STR(Insp_UIDrivenScrollbar,   "Anchors are set by the parent Scrollbar",
                                  "アンカーは親の Scrollbar が決めています")
MYE_STR(Insp_UIDrivenScrollRect,  "The Scroll Rect's scroll position is added to the position",
                                  "位置には Scroll Rect のスクロール位置が足されます")
MYE_STR(Insp_UIDrivenDropdown,    "Height shrinks to fit the Dropdown's options",
                                  "高さは Dropdown の選択肢の数に合わせて縮みます")
MYE_STR(Insp_PmOvRestitution, "Override Restitution", "反発を上書き")

// ---- Deep-Modal インスペクタプレビュー (M76g) ----
// ModalSound 節の末尾 (状態 / セル数 / 6 面ボタン / Export WAV)。sub-06 の
// MakeModalShotPlay をそのまま呼ぶ (spec §4.3)。状態名・面ラベルは可変引数の後ろに
// 渡すだけなので Tr() は printf の唯一の引数にならない (規則 10a)
MYE_STR(Insp_ModalState,       "State: %s (%s)",        "状態: %s (%s)")
MYE_STR(Insp_ModalStateMissing, "Missing",              "未登録")
MYE_STR(Insp_ModalStateBaking,  "Baking...",            "焼成中…")
MYE_STR(Insp_ModalStateReady,   "Ready",                "準備完了")
MYE_STR(Insp_ModalStateFailed,  "Failed",               "失敗")
MYE_STR(Insp_ModalStateNoModel, "No Model",             "モデル無し")
MYE_STR(Insp_ModalCells,       "Cells: %u",             "セル数: %u")
// M76j: 焼く形の出どころ。FBX / glTF のルートに付けた ModalSound が「無言で未登録」だった反省から、
// 何を焼いているか (単体 / 子孫との合成 / 何も無い) を必ず 1 行出す
MYE_STR(Insp_ModalMeshSingle,    "Shape: single mesh",    "形: メッシュ単体")
MYE_STR(Insp_ModalMeshComposite, "Shape: %d meshes combined (self + children)",
                                 "形: %d 個のメッシュを合成 (自分 + 子孫)")
MYE_STR(Insp_ModalMeshNone,      "No mesh: neither this object nor its children have a MeshRenderer",
                                 "メッシュが見つかりません (自分にも子孫にも MeshRenderer がありません)")
MYE_STR(Insp_ModalImpulse,     "Impulse (N*s)",         "力積 (N・s)")
MYE_STR(Insp_ModalTapHeading,  "Tap a face to preview the impact sound:",
                                "面を押すと衝突音を試聴できます:")
MYE_STR(Insp_ModalFacePX,      "+X", "+X")
MYE_STR(Insp_ModalFaceNX,      "-X", "-X")
MYE_STR(Insp_ModalFacePY,      "+Y", "+Y")
MYE_STR(Insp_ModalFaceNY,      "-Y", "-Y")
MYE_STR(Insp_ModalFacePZ,      "+Z", "+Z")
MYE_STR(Insp_ModalFaceNZ,      "-Z", "-Z")
MYE_STR(Insp_ModalExportWav,   "Export WAV",            "WAV を書き出し")
// sub-10 H (reviewer round 1 指摘 2): 面ボタンを押しても Played 以外なら黙って return
// していたため「押しても何も起きない」と「まだ押していない」が UI から区別できなかった。
// 直近の結果を常に出す (Played も含む — 「鳴った」ことも明示する)
MYE_STR(Insp_ModalResultHeading,    "Last shot: %s",                  "直前の結果: %s")
MYE_STR(Insp_ModalResultPlayed,     "played",                          "再生された")
MYE_STR(Insp_ModalResultNotReady,   "mesh not baked yet",              "メッシュが未焼き")
MYE_STR(Insp_ModalResultNoModel,    "no .dmnet loaded",                ".dmnet 未ロード")
MYE_STR(Insp_ModalResultCooldown,   "cooldown",                        "クールダウン中")
MYE_STR(Insp_ModalResultBelowMin,   "below audible minimum (raise Impulse)",
                                     "可聴下限未満 (力積を上げてください)")
MYE_STR(Insp_ModalResultPoolFull,   "voice pool full",                 "再生プール枯渇")
MYE_STR(Insp_ModalResultPlayFailed, "play failed",                     "再生に失敗")

// ---- Source Control (M66b) ----
// "###" の右辺は両言語一致 + テーブル内で一意 (規則 10)。窓名の ID は
// imgui.ini / DockBuilderDockWindow / layouts の panels.json が参照するので変更禁止。
// ★"###" の右辺は **DockBuilderDockWindow / layouts に渡す文字列と 1 バイト一致**
//   させること。ImHashStr は "###" でシードに戻すので、ID は右辺だけで決まる —
//   ここを "SourceControl" (空白なし) にすると DockBuilderDockWindow("Source Control")
//   と別 ID になり、**既定のドック位置が黙って無視されて窓が浮く** (M66b で実際に踏んだ)
MYE_STR(Win_SourceControl,    "Source Control###Source Control", "ソース管理###Source Control")
MYE_STR(Scm_TabChanges,       "Changes###ScmChanges",   "変更###ScmChanges")
MYE_STR(Scm_TabBranches,      "Branches###ScmBranches", "ブランチ###ScmBranches")
MYE_STR(Scm_TabHistory,       "History###ScmHistory",   "履歴###ScmHistory")
MYE_STR(Scm_Refresh,          "Refresh###ScmRefresh",   "更新###ScmRefresh")
MYE_STR(Scm_Settings,         "Settings###ScmSettings", "設定###ScmSettings")
MYE_STR(Scm_NoChanges,        "No changes in the working tree.",
                              "作業ツリーに変更はありません。")
MYE_STR(Scm_ChangeCount,      "%d changed", "%d 件の変更")
MYE_STR(Scm_Detached,         "(detached HEAD)", "(detached HEAD)")
MYE_STR(Scm_NoUpstream,       "no upstream", "追跡ブランチなし")
MYE_STR(Scm_AheadBehind,      "ahead %d / behind %d", "先行 %d / 遅れ %d")
MYE_STR(Scm_MergeInProgress,  "merge in progress - resolve or abort before anything else",
                              "マージ中 — 先に解決するか中止してください")
MYE_STR(Scm_RebaseInProgress, "rebase in progress", "リベース中")
MYE_STR(Scm_Busy,             "working...", "実行中...")
MYE_STR(Scm_Loading,          "reading the repository...", "リポジトリを読んでいます...")
MYE_STR(Scm_SidecarCount,     "+%d sidecar", "+%d サイドカー")
MYE_STR(Scm_SidecarNote,      "The sidecars move with the file they belong to; they are never listed on their own.",
                              "サイドカーは本体と一体で扱います。単独では一覧に出しません。")
MYE_STR(Scm_RenamedFrom,      "renamed from %s", "%s からリネーム")
// ---- 利用不可の理由 (spec §4.3 の Unavailable 8 値) ----
MYE_STR(Scm_NoProject,        "Source control needs a project. Open one from the project manager.",
                              "ソース管理にはプロジェクトが必要です。プロジェクトマネージャーから開いてください。")
MYE_STR(Scm_NoService,        "MyeCollab.dll was not found. Build it with tools\\build_collab.bat (needs rustup stable).",
                              "MyeCollab.dll が見つかりません。tools\\build_collab.bat でビルドしてください (rustup stable が必要)。")
MYE_STR(Scm_ProtoMismatch,    "MyeCollab.dll speaks a different protocol version. Rebuild it with tools\\build_collab.bat.",
                              "MyeCollab.dll のプロトコル版が違います。tools\\build_collab.bat で作り直してください。")
MYE_STR(Scm_NoGit,            "git was not found on PATH. Install Git for Windows.",
                              "git が PATH にありません。Git for Windows を入れてください。")
MYE_STR(Scm_GitTooOld,        "git is too old. 2.11 or newer is required.",
                              "git が古すぎます。2.11 以降が必要です。")
MYE_STR(Scm_NotRepo,          "This project is not inside a git repository.",
                              "このプロジェクトは git リポジトリの中にありません。")
MYE_STR(Scm_NotRepoHint,      "Open Connection / Settings to initialize Git and connect an existing repository.",
                              "接続・設定からGitを初期化し、既存リポジトリへ接続できます。")
MYE_STR(Scm_ToplevelMismatch, "The project root is not the top of the repository.",
                              "プロジェクトルートがリポジトリのトップではありません。")
MYE_STR(Scm_ToplevelHint,     "Repository top: %s",  "リポジトリのトップ: %s")
MYE_STR(Scm_ServiceDied,      "The source control service stopped. Restart the editor.",
                              "ソース管理サービスが停止しました。エディタを再起動してください。")
// ---- canonicalRoot (spec §4.2) ----
MYE_STR(Scm_CanonicalMismatch, "This project was created at a different path.",
                               "このプロジェクトは別のパスで作成されています。")
MYE_STR(Scm_CanonicalRecorded, "recorded: %s", "記録: %s")
MYE_STR(Scm_AdoptCanonical,    "Use this path###ScmAdoptCanonical",
                               "このパスを正にする###ScmAdoptCanonical")
MYE_STR(Scm_AdoptDone,         "project.mye.json now points at this path.",
                               "project.mye.json をこのパスで書き換えました。")
MYE_STR(Scm_AdoptFailed,       "Could not write project.mye.json.",
                               "project.mye.json を書き換えられませんでした。")
MYE_STR(Scm_HeadMoved,         "HEAD moved outside the editor. Restarting is recommended.",
                               "外部で HEAD が移動しました。再起動を推奨します。")
// ---- error.code -> 文言 (spec §4.3。未知の code は detail をそのまま出す) ----
MYE_STR(ScmErr_NotRepo,        "not a git repository", "git リポジトリではありません")
MYE_STR(ScmErr_ToplevelMismatch, "the project root is not the repository top",
                                 "プロジェクトルートがリポジトリのトップではありません")
MYE_STR(ScmErr_GitMissing,     "git was not found", "git が見つかりません")
MYE_STR(ScmErr_GitTooOld,      "git is too old (2.11+ required)", "git が古すぎます (2.11 以降が必要)")
MYE_STR(ScmErr_IdentityMissing, "user.name / user.email are not set",
                                "user.name / user.email が設定されていません")
MYE_STR(ScmErr_LocalChanges,   "local changes would be overwritten",
                               "ローカルの変更が上書きされます")
MYE_STR(ScmErr_LockedIndex,    "the index is locked by another git process",
                               "index が他の git プロセスにロックされています")
MYE_STR(ScmErr_LockedFile,     "a file is locked by another process",
                               "ファイルが他のプロセスにロックされています")
MYE_STR(ScmErr_AuthFailed,     "authentication failed", "認証に失敗しました")
MYE_STR(ScmErr_NonFastForward, "the remote has commits you do not have - pull first",
                               "リモートに未取得のコミットがあります。先に pull してください")
MYE_STR(ScmErr_Conflict,       "the merge produced conflicts", "マージで競合が発生しました")
MYE_STR(ScmErr_MergeInProgress, "a merge is already in progress", "すでにマージ中です")
MYE_STR(ScmErr_NothingToCommit, "nothing is staged", "ステージされたものがありません")
MYE_STR(ScmErr_Network,        "the network is unreachable", "ネットワークに到達できません")
MYE_STR(ScmErr_InternalPanic,  "the source control service crashed",
                               "ソース管理サービスがクラッシュしました")
MYE_STR(ScmErr_ServiceDead,    "the source control service is no longer running",
                               "ソース管理サービスは停止しています")
MYE_STR(ScmErr_BadRequest,     "the service rejected the request",
                               "サービスが要求を受け付けませんでした")
MYE_STR(ScmErr_GitFailed,      "git failed", "git が失敗しました")
MYE_STR(ScmErr_Timeout,        "the service did not answer in time",
                               "サービスが時間内に応答しませんでした")
// ---- M66c: stage / unstage / commit / History / diff ----
MYE_STR(Scm_Stage,             "Stage###ScmStage",     "ステージ###ScmStage")
MYE_STR(Scm_Unstage,           "Unstage###ScmUnstage", "ステージ解除###ScmUnstage")
MYE_STR(Scm_SelectedCount,     "%d selected", "%d 件選択")
MYE_STR(Scm_SelectToStage,     "Select a file or a folder to stage it. The .meta and .terrain.edit sidecars follow it automatically.",
                               "ファイルまたはフォルダを選ぶとステージできます。.meta と .terrain.edit は自動で一緒に動きます。")
MYE_STR(Scm_DiffStaged,        "staged###ScmDiffStaged", "ステージ済み###ScmDiffStaged")
MYE_STR(Scm_DiffPick,          "Select a file to see its diff.", "ファイルを選ぶと差分が出ます。")
MYE_STR(Scm_DiffEmpty,         "No textual diff (new, binary or unchanged on this side).",
                               "テキスト差分はありません (未追跡 / バイナリ / こちら側は無変更)。")
MYE_STR(Scm_DiffTruncated,     "The diff was too large and has been truncated.",
                               "差分が大きすぎるため途中で切りました。")
MYE_STR(Scm_CommitMessage,     "Commit message", "コミットメッセージ")
MYE_STR(Scm_Commit,            "Commit###ScmCommit", "コミット###ScmCommit")
MYE_STR(Scm_SaveAndCommit,     "Save and commit###ScmSaveAndCommit",
                               "保存してコミット###ScmSaveAndCommit")
MYE_STR(Scm_UnsavedNotIncluded, "Unsaved edits are not part of the commit.",
                                "未保存の変更は含まれません。")
MYE_STR(Scm_IdentitySetup,     "Set author name and email in Connection / Settings.",
                               "接続・設定で作者名とメールアドレスを設定してください。")
MYE_STR(Scm_CommitDone,        "Committed %s", "コミットしました: %s")
MYE_STR(Scm_HistoryEmpty,      "No commits yet.", "まだコミットがありません。")
MYE_STR(Scm_HistoryPick,       "Select a commit to read its full subject.",
                               "コミットを選ぶと件名の全文が出ます。")
MYE_STR(Scm_PerfCompare,       "Compare performance with this commit###ScmPerfCompare",
                               "このコミットと性能比較###ScmPerfCompare")
MYE_STR(Scm_PerfDispatching,   "Starting Performance CI...", "Performance CI を起動中...")
MYE_STR(Scm_PerfOpenRun,       "Open CI run###ScmPerfOpenRun", "CI 実行を開く###ScmPerfOpenRun")

// ---- M66n: フォルダ単位の選択 / すべてステージ ----
// ★「すべて解除」を「すべてステージ解除」にしないのは幅の都合 (既定のドック幅では
//   ボタン 2 個で切れる)。直上の行が「ステージ / ステージ解除」なので、この行の
//   「解除」が何の解除かは並びで読める
MYE_STR(Scm_StageAll,          "Stage all###ScmStageAll",     "すべてステージ###ScmStageAll")
MYE_STR(Scm_UnstageAll,        "Unstage all###ScmUnstageAll", "すべて解除###ScmUnstageAll")
MYE_STR(Scm_FolderCount,       "%d file(s) under this folder", "このフォルダ配下 %d 件")


// ---- M66d: 破棄 (revert) / 書き込みトランザクションのゲート ----
MYE_STR(Scm_Discard,           "Discard selected###ScmDiscard", "選択を破棄###ScmDiscard")
MYE_STR(Scm_DiscardAll,        "Discard all###ScmDiscardAll",   "すべて破棄###ScmDiscardAll")
MYE_STR(Scm_DiscardTitle,      "Discard changes###ScmDiscardModal",
                               "変更を破棄###ScmDiscardModal")
MYE_STR(Scm_DiscardBody,       "Discard the changes in %d file(s)? This cannot be undone.",
                               "%d 件のファイルの変更を破棄しますか? 元には戻せません。")
MYE_STR(Scm_DiscardUntracked,  "%d untracked file(s) will be DELETED from disk.",
                               "未追跡ファイル %d 件はディスクから削除されます。")
MYE_STR(Scm_DiscardConfirm,    "Discard###ScmDiscardConfirm", "破棄する###ScmDiscardConfirm")
MYE_STR(Scm_DiscardDone,       "Discarded %d file(s)", "%d 件の変更を破棄しました")
MYE_STR(Scm_OpRunning,         "Running git...", "git を実行しています...")
// ★15 秒を超えたときだけ出す (M66k、spec §4.4)。書式指定子を持たせない —
//   経過秒を出すと「あと少しで終わる」と読まれる。伝えたいのは「終了してよい」の 1 点
MYE_STR(Scm_OpStuckHint,       "Still running. If it never comes back, quit the editor: every document was saved before this started, so you only lose the undo history.",
                               "まだ実行中です。戻らない場合はエディタを終了してください。開始前にすべての文書が保存されているので、失われるのは undo 履歴だけです。")
MYE_STR(Scm_ResultTitle,       "Source control###ScmOpResult", "ソース管理###ScmOpResult")
MYE_STR(Scm_StagePlanA,        "Applied in place - no restart, no reopen.",
                               "その場で反映されます (再起動も開き直しも不要)。")
MYE_STR(Scm_StagePlanB,        "The open document will be reopened.",
                               "開いている文書を読み直します。")
MYE_STR(Scm_StagePlanC,        "The editor has to restart afterwards.",
                               "このあとエディタの再起動が必要になります。")
MYE_STR(Scm_RestartTitle,      "Restart required###ScmRestartModal",
                               "再起動が必要です###ScmRestartModal")
MYE_STR(Scm_RestartBody,       "The change touches schemas or asset identities. The editor restarts with the same project.",
                               "スキーマまたはアセット ID が変わりました。同じプロジェクトでエディタを起動し直します。")
MYE_STR(Scm_RestartNow,        "Restart now###ScmRestartNow", "今すぐ再起動###ScmRestartNow")
MYE_STR(Scm_RestartFailed,     "Could not restart. Close the editor and start it again yourself.",
                               "再起動できませんでした。エディタを閉じて自分で起動し直してください。")
MYE_STR(Scm_SceneGone,         "The scene you had open is gone. Started an empty scene.",
                               "開いていたシーンが無くなりました。空のシーンに切り替えます。")
MYE_STR(Scm_RebuildScriptsHint, "C++ scripts changed - press Rebuild Scripts in the Asset Browser.",
                                "C++ スクリプトが変わりました。Asset Browser の Rebuild Scripts を押してください。")
MYE_STR(Scm_Blocked,           "Cannot run right now:", "今は実行できません:")
MYE_STR(GateB_SceneDirty,      "the scene has unsaved changes", "シーンに未保存の変更があります")
MYE_STR(GateB_ActorEdit,       "an asset is open in mini-scene edit mode",
                               "ミニシーン編集モードでアセットを開いています")
MYE_STR(GateB_AnimationDirty,  "the Animation window has unsaved changes",
                               "Animation ウィンドウに未保存の変更があります")
MYE_STR(GateB_ControllerDirty, "the Animator window has unsaved changes",
                               "Animator ウィンドウに未保存の変更があります")
MYE_STR(GateB_MixerDirty,      "the Audio Mixer has unsaved changes",
                               "Audio Mixer に未保存の変更があります")
MYE_STR(GateB_ProjectSettingsDirty, "Project Settings has unsaved changes",
                                    "Project Settings に未保存の変更があります")
MYE_STR(GateB_Playing,         "the game is playing", "再生中です")
MYE_STR(GateB_NetActive,       "a network session is running", "ネットセッション中です")
MYE_STR(GateB_BuildRunning,    "a build is running", "ビルドを実行中です")
MYE_STR(GateB_ScriptBuildRunning, "a script build is running", "スクリプトのビルドを実行中です")
MYE_STR(GateB_OpInFlight,      "another git operation is still running",
                               "別の git 操作を実行中です")
MYE_STR(GateB_MergeInProgress, "a merge or rebase is in progress", "マージ / リベースの途中です")
MYE_STR(GateB_ServiceUnavailable, "source control is not available",
                                  "ソース管理が利用できません")

// ---- M66e: ブランチ (一覧 / 作成 / 切替) と差分の別窓 ----
// ★"###" の右辺は DockBuilderDockWindow("Diff") / layouts の panels.json と
//   **1 バイト一致**させること (不一致だと既定ドックが黙って無視される)
MYE_STR(Win_Diff,              "Diff###Diff", "差分###Diff")
MYE_STR(Scm_BranchLocal,       "Local", "ローカル")
MYE_STR(Scm_BranchRemote,      "Remote", "リモート")
MYE_STR(Scm_BranchCurrent,     "current", "現在")
MYE_STR(Scm_BranchTracking,    "tracks %s", "追跡: %s")
MYE_STR(Scm_BranchNone,        "No branches yet (the repository has no commits).",
                               "ブランチがありません (コミットが 1 つもありません)。")
MYE_STR(Scm_BranchPick,        "Select a branch to switch to it.",
                               "切り替えたいブランチを選んでください。")
MYE_STR(Scm_Switch,            "Switch###ScmSwitch", "切替###ScmSwitch")
MYE_STR(Scm_NewBranch,         "New###ScmNewBranch", "作成###ScmNewBranch")
MYE_STR(Scm_NewBranchTitle,    "New branch###ScmNewBranchModal",
                               "ブランチの作成###ScmNewBranchModal")
MYE_STR(Scm_NewBranchName,     "Name###ScmNewBranchName", "名前###ScmNewBranchName")
MYE_STR(Scm_NewBranchFrom,     "Starts from %s (the current branch).",
                               "%s (現在のブランチ) から作ります。")
MYE_STR(Scm_NewBranchCreate,   "Create###ScmNewBranchCreate", "作成する###ScmNewBranchCreate")
MYE_STR(Scm_BranchCreated,     "Created branch %s", "ブランチ %s を作成しました")
MYE_STR(Scm_SwitchTitle,       "Switch branch###ScmSwitchModal",
                               "ブランチの切替###ScmSwitchModal")
MYE_STR(Scm_SwitchTo,          "Switch to %s", "%s へ切り替えます")
MYE_STR(Scm_SwitchChecking,    "checking what would change...", "何が変わるか調べています...")
MYE_STR(Scm_SwitchBody,        "%d file(s) will be replaced on disk.",
                               "ディスク上の %d 件のファイルが入れ替わります。")
MYE_STR(Scm_SwitchConfirm,     "Switch###ScmSwitchConfirm", "切り替える###ScmSwitchConfirm")
MYE_STR(Scm_CheckoutDone,      "Switched to %s (%d file(s))",
                               "%s へ切り替えました (%d 件)")
MYE_STR(Scm_OverwriteHint,     "Discard the changes in these files first, then switch again.",
                               "先にこれらのファイルの変更を破棄してから切り替えてください。")
MYE_STR(Scm_MergeLeftover,     "A merge or rebase from an earlier session is still open.",
                               "前回のマージ / リベースが途中のままです。")
MYE_STR(Scm_ScriptBuildDone,   "Script build finished", "スクリプトのビルドが終わりました")
// M66m: 初回自動ビルド (DLL が無いときだけ、cargo があれば黙って試す)。失敗はトーストにしない
// (ログのみ) ので文言は成功の 1 本だけでよい
MYE_STR(Scm_CollabBuildDone,   "Source control finished building - ready to use",
                               "Source Control のビルドが終わりました。使えるようになりました")
// ★書式指定子を持たせない。失敗経路は 2 つ (起動できなかった / 終了コードが 0 でない)
//   あり、片方はログのパスを持たない。詳細 (パスと exit code) はログへ出す
MYE_STR(Scm_ScriptBuildFailed, "Script build failed - see the console log.",
                               "スクリプトのビルドが失敗しました。コンソールのログを見てください。")
// 2026-09-18: 起動時の自動焼き直し (初回ロードに失敗したときだけ 1 回)。
// ★失敗の文言を手押しと分けている — 自動経路が失敗したときは「古いスクリプトのまま動いて
//   いる」のではなく「1 本もロードされていない」= ワールドが別物、という重い事実を伝える
MYE_STR(Scm_ScriptAutoRebuild, "GameLogic.dll could not be loaded - rebuilding the C++ scripts",
                               "GameLogic.dll をロードできませんでした。C++ スクリプトを焼き直しています")
MYE_STR(Scm_ScriptAutoRebuildFailed,
                               "Script build failed - NO C++ scripts are loaded. See the console log.",
                               "スクリプトのビルドが失敗しました。C++ スクリプトは 1 本もロードされていません。コンソールのログを見てください。")
// ---- M66f: fetch / pull / push + 背景 fetch の設定 ----
MYE_STR(Scm_Fetch,             "Fetch###ScmFetch", "取得###ScmFetch")
MYE_STR(Scm_Pull,              "Pull###ScmPull",   "取り込み###ScmPull")
MYE_STR(Scm_Push,              "Push###ScmPush",   "送信###ScmPush")
MYE_STR(Scm_NoRemote,          "No remote is configured for this repository.",
                               "このリポジトリにはリモートが設定されていません。")
MYE_STR(Scm_UpToDate,          "Up to date with %s.", "%s と同じ状態です。")
// ★書式指定子の**並び**を en / ja で一致させること (%d → %s)。
//   日本語の語順に合わせて入れ替えると、片方の言語でだけ引数が入れ替わって落ちる
MYE_STR(Scm_BehindBanner,      "%d new commit(s) on %s", "新しいコミットが %d 件 (%s)")
MYE_STR(Scm_AheadBanner,       "%d commit(s) to push", "送信していないコミットが %d 件")
MYE_STR(Scm_PullTitle,         "Pull###ScmPullModal", "取り込み###ScmPullModal")
MYE_STR(Scm_PullBody,          "%d file(s) will be replaced on disk.",
                               "%d 件のファイルがディスク上で入れ替わります。")
MYE_STR(Scm_PullConfirm,       "Pull###ScmPullConfirm", "取り込む###ScmPullConfirm")
MYE_STR(Scm_PullDone,          "Pulled %d file(s)", "%d 件を取り込みました")
MYE_STR(Scm_PullMergeHint,     "Your branch and the remote have both moved on. Pulling will create a merge commit.",
                               "こちらとリモートの両方が進んでいます。取り込むとマージコミットが作られます。")
MYE_STR(Scm_PullMerge,         "Merge and pull###ScmPullMerge",
                               "マージして取り込む###ScmPullMerge")
MYE_STR(Scm_PullMergeNote,     "A merge commit will be added to the history.",
                               "履歴にマージコミットが 1 件増えます。")
// ★ScmErr_NonFastForward (赤字の理由) と**別のことを書く**。同じ文を 2 行並べても
//   読み手は 1 行分の情報しか得られない — ここは「次に何を押すか」だけを書く
MYE_STR(Scm_PushHintPullFirst, "Press Pull to bring them in, then push again.",
                               "「取り込み」を押してから、もう一度送信してください。")
MYE_STR(Scm_PushDone,          "Pushed to %s", "%s へ送信しました")
MYE_STR(Scm_AuthHint,          "Credential Manager should ask for your account. If you closed it, run 'git push' once in a terminal.",
                               "資格情報マネージャーが認証を求めます。閉じてしまった場合はターミナルで一度 git push を実行してください。")
MYE_STR(Scm_FetchFailed,       "Background fetch failed: %s",
                               "背景での取得に失敗しました: %s")
MYE_STR(Scm_AutoFetch,         "Fetch in the background###ScmAutoFetch",
                               "背景で取得する###ScmAutoFetch")
MYE_STR(Scm_FetchInterval,     "Every (minutes)###ScmFetchInterval",
                               "間隔 (分)###ScmFetchInterval")
MYE_STR(Scm_FetchNote,         "Background fetch never opens a credential dialog.",
                               "背景での取得は資格情報のダイアログを出しません。")

// ---- M66h: 推奨 .gitignore (spec §2 の S10) ----
// ★「足りない行だけを末尾に追記」と言い切る。
//   既存の .gitignore を書き換えると思われると、誰も押さない
MYE_STR(Scm_ApplyGitignore,    "Update .gitignore###ScmApplyGitignore",
                               "推奨 .gitignore を適用###ScmApplyGitignore")
MYE_STR(Scm_GitignoreOk,       "The recommended lines are already there.",
                               "推奨行はすべて入っています。")
MYE_STR(Scm_GitignoreMissing,  "%d recommended line(s) will be appended (nothing else is touched):",
                               "推奨行を %d 行、末尾に追記します (既存行は触りません):")
MYE_STR(Scm_GitignoreDone,     "Appended %d line(s) to .gitignore",
                               ".gitignore に %d 行追記しました")
MYE_STR(Scm_GitignoreFailed,   "Could not write .gitignore - see the log.",
                               ".gitignore を書けませんでした。ログを見てください。")

// ---- M66g: 競合 (一覧の競合モード / ours / theirs / 中止 / 完了) ----
// ★競合中は Changes タブが**丸ごとこの一覧に置き換わる** (spec §4.1 決定 9)。
//   タブもボタンも増やさない — 競合中にできることは解決か中止しかない
MYE_STR(Scm_ConflictMode,      "The merge stopped on conflicts. Resolve them or abort.",
                               "マージが競合して止まっています。解決するか中止してください。")
MYE_STR(Scm_ConflictCount,     "%d file(s) still conflicting", "未解決 %d 件")
MYE_STR(Scm_ConflictMerged,    "%d file(s) merged cleanly and are already applied.",
                               "競合しなかった %d 件は反映済みです。")
MYE_STR(Scm_ConflictAllResolved, "Everything is resolved - finish the merge.",
                                 "すべて解決しました。マージを完了してください。")
MYE_STR(Scm_ConflictRemaining, "%d file(s) are still unresolved.", "未解決が %d 件あります。")
MYE_STR(Scm_AbortMerge,        "Abort###ScmAbortMerge", "中止###ScmAbortMerge")
MYE_STR(Scm_ContinueMerge,     "Finish###ScmContinueMerge", "完了###ScmContinueMerge")
MYE_STR(Scm_MergeTool,         "Tool###ScmMergeTool", "外部ツール###ScmMergeTool")
MYE_STR(Scm_MergeToolOpened,   "Opened git mergetool in a console window.",
                               "コンソールで git mergetool を開きました。")
MYE_STR(Scm_MergeToolFailed,   "Could not start git mergetool - see the log.",
                               "git mergetool を起動できませんでした。ログを見てください。")
MYE_STR(Scm_TakeOurs,          "ours###ScmTakeOurs", "自分###ScmTakeOurs")
MYE_STR(Scm_TakeTheirs,        "theirs###ScmTakeTheirs", "相手###ScmTakeTheirs")
MYE_STR(Scm_TakeOursHint,      "Keep your version of the file.", "自分の版を採ります。")
MYE_STR(Scm_TakeTheirsHint,    "Take the incoming version of the file.", "相手の版を採ります。")
// ★片側の版が無い競合 (modify/delete) は「採る」が「消す」になる。
//   同じボタンで意味が変わるので、押す前に言う
MYE_STR(Scm_TakeDeletesHint,   "That side deleted the file - choosing it removes the file.",
                               "その側では削除されています。選ぶとファイルが消えます。")
MYE_STR(Scm_ConflictHint,      "Resolve the files in the Changes tab, then finish the merge.",
                               "「変更」タブで解決してから、マージを完了してください。")
MYE_STR(Scm_ContinueBlocked,   "Some files are still unresolved.",
                               "まだ解決していないファイルがあります。")
// ★保存 = 競合マーカーを潰して黙って ours を選ぶのと同じ (spec §7)。止める
MYE_STR(Scm_SaveBlockedConflict, "This document is conflicting. Resolve it before saving.",
                                 "この文書は競合中です。保存する前に解決してください。")
MYE_STR(Scm_AbortTitle,        "Abort merge###ScmAbortModal", "マージの中止###ScmAbortModal")
MYE_STR(Scm_AbortBody,         "The merge is undone and everything it brought in is lost.",
                               "マージを取り消します。降ってきた変更は失われます。")
MYE_STR(Scm_AbortConfirm,      "Abort###ScmAbortConfirm", "中止する###ScmAbortConfirm")
MYE_STR(Scm_AbortDone,         "Aborted the merge (%d file(s))", "マージを中止しました (%d 件)")
MYE_STR(Scm_ContinueTitle,     "Finish merge###ScmContinueModal",
                               "マージの完了###ScmContinueModal")
MYE_STR(Scm_ContinueBody,      "%d file(s) are recorded as one merge commit.",
                               "%d 件を 1 つのマージコミットとして記録します。")
MYE_STR(Scm_ContinueConfirm,   "Finish###ScmContinueConfirm", "完了する###ScmContinueConfirm")
MYE_STR(Scm_ContinueDone,      "Finished the merge (%d file(s))", "マージを完了しました (%d 件)")
// 競合の種別 (porcelain v2 の u レコードの XY 由来)。表示専用
MYE_STR(ScmConf_BothModified,  "both changed it", "両方が変更")
MYE_STR(ScmConf_AddedByBoth,   "both added it", "両方が追加")
MYE_STR(ScmConf_DeletedByThem, "they deleted it", "相手が削除")
MYE_STR(ScmConf_DeletedByUs,   "you deleted it", "自分が削除")
MYE_STR(ScmConf_BothDeleted,   "both deleted it", "両方が削除")
MYE_STR(ScmConf_AddedByUs,     "you added it", "自分が追加")
MYE_STR(ScmConf_AddedByThem,   "they added it", "相手が追加")
MYE_STR(ScmConf_Unmerged,      "could not be merged", "マージできませんでした")

// ---- M80i: 破壊物 (Destructible) の Inspector ----
MYE_STR(Insp_FractureGenerate,  "Generate Pieces",  "破片を生成")
MYE_STR(Insp_FractureBaking,    "Baking: %s",        "焼いています: %s")
MYE_STR(Insp_FractureCancel,    "Cancel",            "取り消し")
MYE_STR(Insp_FractureStageClosedCheck, "checking closed",   "閉じ判定")
MYE_STR(Insp_FractureStageVoxelize,    "voxelizing",         "ボクセル化")
MYE_STR(Insp_FractureStageSplit,       "splitting",          "分割")
MYE_STR(Insp_FractureStageHull,        "convex hulls",       "凸包")
MYE_STR(Insp_FractureStateNone,  "Not generated",    "未生成")
MYE_STR(Insp_FractureStateReady, "Generated: %d piece(s), %d neighbor(s) dropped, %d merged",
                                 "生成済み: 破片 %d 個、隣接の切り捨て %d、統合 %d")
MYE_STR(Insp_FractureStateFailed, "Bake failed: %s", "焼きに失敗: %s")
MYE_STR(Insp_FractureCancelled,   "Bake cancelled",  "焼きを取り消しました")
MYE_STR(Insp_FractureOpenMeshReason,
        "Not a closed mesh: %d boundary edge(s) / %d non-manifold edge(s) / %d orientation mismatch(es)",
        "閉じていません: 境界辺 %d 本 / 非多様体辺 %d 本 / 向き不一致 %d 本")
MYE_STR(Insp_FractureVoxelizeHint,
        "Switch \"Open Mesh\" to allow voxelization to make this breakable.",
        "「開いたメッシュ」をボクセル化を許容に切り替えると割れます")
MYE_STR(Insp_FracturePrefabDisabled,
        "Disabled on prefab instances (adding/removing children isn't recorded as an override).",
        "プレハブインスタンスでは無効です (子の増減は上書きとして記録されません)")
MYE_STR(Insp_FracturePlayModeDisabled,
        "Disabled while playing (Stop reverts the scene, discarding the generated pieces).",
        "再生中は無効です (Stop でシーンが巻き戻り、生成した破片は消えます)")
MYE_STR(Insp_FractureSkinNoWeights,
        "Couldn't read bone weights for this mesh (enable the model cache and reload it).",
        "このメッシュのボーンウェイトを読み取れません（モデルキャッシュを有効にして読み込み直してください）")
MYE_STR(Insp_FractureNoMesh,
        "No mesh: add a MeshRenderer with a mesh first.",
        "メッシュがありません。メッシュ付きの MeshRenderer が必要です")
MYE_STR(Insp_FractureMismatch,
        "Asset/child mismatch: this Destructible won't break at runtime.",
        "資産と子が一致していません。実行時に割れません")
// M80k: sub-11 の実測 (bench.md) に基づく推奨上限の警告。ハード上限 256 はそのまま
MYE_STR(Insp_FracturePieceCountHigh,
        "%d piece(s) exceeds the recommended 64 per Destructible (Release physics+fracture "
        "cost grows faster than linearly past that, see bench.md).",
        "破片 %d 個は 1 Destructible あたりの推奨 64 個を超えています "
        "(Release では物理+破壊のコストが線形より速く増える、bench.md 参照)")
MYE_STR(Scm_ActionTitle, "Review Git operation###ScmAction", "Git操作の確認###ScmAction")
MYE_STR(Scm_ActionConfirm, "Run confirmed operation###ScmActionRun", "確認した操作を実行###ScmActionRun")
MYE_STR(Scm_ActionDiff, "Commit / file diff###ScmActionDiff", "差分を表示###ScmActionDiff")
MYE_STR(Scm_ActionSingleDiff, "Select one file to view its diff.", "差分表示は単一ファイルを選択してください。")
MYE_STR(Scm_ActionUntrack, "Untrack (keep local)###ScmUntrack", "追跡解除（ローカル保持）###ScmUntrack")
MYE_STR(Scm_ActionUntrackIgnore, "Untrack and add ignore###ScmUntrackIgnore", "追跡解除＋ignore追加###ScmUntrackIgnore")
MYE_STR(Scm_ActionIgnore, "Add ignore###ScmIgnore", "ignore追加###ScmIgnore")
MYE_STR(Scm_ActionCopyPath, "Copy absolute paths###ScmCopyPath", "絶対パスをコピー###ScmCopyPath")
MYE_STR(Scm_ActionCopySha, "Copy full SHA###ScmCopySha", "完全SHAをコピー###ScmCopySha")
MYE_STR(Scm_ActionCopySubject, "Copy subject###ScmCopySubject", "件名をコピー###ScmCopySubject")
MYE_STR(Scm_ActionCopyName, "Copy branch name###ScmCopyName", "ブランチ名をコピー###ScmCopyName")
MYE_STR(Scm_ActionRename, "Rename local branch###ScmRenameBranch", "ローカルブランチ名変更###ScmRenameBranch")
MYE_STR(Scm_ActionDelete, "Delete merged local branch###ScmDeleteBranch", "マージ済みローカルブランチ削除###ScmDeleteBranch")
MYE_STR(Scm_ActionSoft, "Soft reset to this commit###ScmSoft", "このコミットへsoft reset###ScmSoft")
MYE_STR(Scm_ActionMixed, "Mixed reset to this commit###ScmMixed", "このコミットへmixed reset###ScmMixed")
MYE_STR(Scm_ActionRevert, "Revert commit###ScmCommitRevert", "コミットをrevert###ScmCommitRevert")
MYE_STR(Scm_ActionCherry, "Cherry-pick commit###ScmCherry", "コミットをcherry-pick###ScmCherry")
MYE_STR(Scm_ActionCleanRequired, "Requires a clean local branch, including untracked files, and no unsaved documents or running operations.", "未追跡を含むGit変更・未保存文書・実行中操作がないローカルブランチが必要です。")
MYE_STR(Scm_ActionReview, "Review all target files and exclusions. Related .meta / .terrain.edit files are included. Click a path to reveal it.", "対象と除外理由を確認してください。関連する.meta／.terrain.editも含みます。パスを押すと場所を開きます。")
MYE_STR(Scm_ActionUntrackNote, "Keep local files; remove them from the index. The next commit records deletions. Without ignore rules they reappear as untracked. No force or automatic unstaging.", "ローカルファイルを保持してindexから外します。次回コミットではGit上の削除になります。ignoreなしでは未追跡として再表示されます。強制実行や自動ステージ解除は行いません。")
MYE_STR(Scm_ActionIgnoreNote, "Append rules to the root .gitignore. Detect disk changes from confirmation start until immediately before execution. Save external edits first; unsaved external buffers cannot be detected. Ignore alone does not untrack files. If appending fails after untracking, the completed untracking remains.", "ルートの.gitignoreに追記します。確認開始から実行直前までのディスク上の変更を検出します。外部編集中なら先に保存してください。外部の未保存内容は検出しません。ignoreのみでは追跡解除されません。追跡解除後の追記失敗では、追跡解除済みの状態を保持します。")
MYE_STR(Scm_ActionSoftNote, "Move HEAD to SHA, keeping index and local files. Differences remain staged. An upstream push may be rejected.", "HEADをSHAへ移動し、indexとローカルファイルを保持します。差分はステージに残ります。上流への通常pushが拒否される可能性があります。")
MYE_STR(Scm_ActionMixedNote, "Move HEAD and index to SHA, keeping local files. Differences become unstaged or untracked. An upstream push may be rejected.", "HEADとindexをSHAへ戻し、ローカルファイルを保持します。差分は未ステージまたは未追跡になります。上流への通常pushが拒否される可能性があります。")
MYE_STR(Scm_ActionDiscardNote, "Discard working-file changes using the index version. Untracked files in this list are permanently deleted.", "作業ファイルの変更を破棄してindexの内容へ戻します。一覧内の未追跡ファイルは完全に削除されます。")
MYE_STR(Scm_ActionDeleteNote, "Remove the merged local branch reference to retire it. Local files and remote branches are unchanged. Recovery: git branch <name> <SHA>.", "役目を終えたマージ済みローカルブランチの参照を削除します。ローカルファイルとリモートブランチは保持します。復旧: git branch <名前> <SHA>。")
MYE_STR(Scm_ActionRecovery, "For reset recovery, first preserve newly edited files, then git reset --soft <original HEAD>. Commit revert creates an inverse commit; cherry-pick applies a commit. Conflicts can be continued or aborted in Changes.", "resetからの復旧は新たな編集を保全してから git reset --soft <元HEAD> を実行してください。コミットrevertは逆変更のコミット作成、cherry-pickは変更の適用です。競合は変更一覧から継続・中止できます。")
MYE_STR(Scm_ActionExcluded, "Excluded", "除外")
MYE_STR(Scm_ActionCompleted, "Completed:", "処理済み:")
MYE_STR(Scm_ActionRemaining, "Not completed:", "未完了:")
MYE_STR(Scm_ActionDone, "Git operation completed.", "Git操作が完了しました。")
MYE_STR(Scm_ActionUpdateService, "This Git service is too old for this operation. Rebuild MyeCollab.dll and restart the editor.", "このGitサービスは新操作に未対応です。MyeCollab.dllを再ビルドしてEditorを再起動してください。")
MYE_STR(Scm_ActionFirstParent, "Merge commit: diff against the first parent.", "マージコミット: 第1親との差分です。")
MYE_STR(Scm_ActionBaseline, "Set comparison baseline###ScmBaseline", "比較の基準に設定###ScmBaseline")
MYE_STR(Scm_ActionContinue, "Continue Git operation###ScmOpContinue", "Git操作を継続###ScmOpContinue")
MYE_STR(Scm_ActionAbort, "Abort Git operation###ScmOpAbort", "Git操作を中止###ScmOpAbort")
MYE_STR(Scm_ActionInProgress, "Git operation in progress: %s", "進行中のGit操作: %s")
MYE_STR(Scm_ActionNoTargets, "No eligible targets for this operation.", "この操作が可能な対象がありません。")
MYE_STR(Scm_ActionStageNote, "Missing asset .meta files are prepared before this preview and retained if cancelled. The index changes only after confirmation.", "不足するアセットの.metaはプレビュー前に補完し、取消し時も保持します。indexの変更は確認後に行います。")
MYE_STR(Scm_ActionMetaFailed, "Could not prepare asset metadata; staging stopped.", "アセットの.metaを補完できないため、ステージを停止しました。")
MYE_STR(Scm_ActionMergeDisabled, "Applying a merge commit requires selecting a parent and is unavailable here.", "マージコミットの適用は親の選択が必要なため、ここでは実行できません。")
MYE_STR(Scm_ActionBranchProtected, "Only local branches merged into HEAD and unused by any worktree can be deleted.", "HEADへマージ済みで、どのworktreeも使用していないローカルブランチのみ削除できます。")
MYE_STR(Scm_ActionPerfDiff, "Git commit diff###PerfCommitDiff", "Gitコミット差分###PerfCommitDiff")
MYE_STR(Scm_ActionAbortTitle, "Abort Git operation###ScmActionAbortModal", "Git操作の中止###ScmActionAbortModal")
MYE_STR(Scm_ActionContinueTitle, "Continue Git operation###ScmActionContinueModal", "Git操作の継続###ScmActionContinueModal")
MYE_STR(Scm_ActionAbortNote, "Abort the current Git operation. Its applied changes and conflict resolutions may be lost; review the affected paths.", "進行中のGit操作を中止します。その操作の適用内容や競合解決の編集が失われる場合があります。対象パスを確認してください。")
MYE_STR(Scm_ActionContinueNote, "Continue the current Git operation using staged conflict resolutions. A commit may be created without opening an external editor.", "ステージ済みの競合解決内容を使ってGit操作を継続します。外部エディタを開かずにコミットを作成する場合があります。")

MYE_STR(Scm_SetupSettings, "Connection / Settings", "接続・設定")
MYE_STR(Scm_SetupWindow, "Git Setup###ScmSetup", "Gitセットアップ###ScmSetup")
MYE_STR(Scm_SetupReadHint, "Stored accounts do not prove access. Connection verifies read access only, not push permission.", "保存済みアカウントとアクセス成功は別です。接続確認は読み取りのみで、Push権限は保証しません。")
MYE_STR(Scm_SetupWaiting, "Waiting for Git / browser authentication...", "Git操作・ブラウザ認証を待っています…")
MYE_STR(Scm_SetupCancel, "Cancel", "キャンセル")
MYE_STR(Scm_SetupRefresh, "Refresh settings", "設定を更新")
MYE_STR(Scm_SetupLogin, "Sign in to GitHub", "GitHubへログイン")
MYE_STR(Scm_SetupBranch, "Initial branch", "初期ブランチ")
MYE_STR(Scm_SetupInit, "Initialize Git", "Gitを初期化")
MYE_STR(Scm_SetupLocal, "Save author and account in this project only.", "作者とアカウントをこのプロジェクトのみに保存します。")
MYE_STR(Scm_SetupName, "Author name", "作者名")
MYE_STR(Scm_SetupEmail, "Author email", "メールアドレス")
MYE_STR(Scm_SetupAccount, "Stored GitHub account", "保存済みGitHubアカウント")
MYE_STR(Scm_SetupSaveIdentity, "Save author / account", "作者・アカウントを保存")
MYE_STR(Scm_SetupUrl, "GitHub HTTPS URL", "GitHub HTTPS URL")
MYE_STR(Scm_SetupPushUrl, "An explicit push URL exists. Update it outside this setup.", "個別のPush URLが設定されています。この設定画面では変更できません。")
MYE_STR(Scm_SetupConnect, "Verify and connect", "接続確認して登録")
MYE_STR(Scm_SetupConfirm, "Confirm Git setup###ScmSetupConfirm", "Gitセットアップの確認###ScmSetupConfirm")
MYE_STR(Scm_SetupApply, "Apply", "適用")
MYE_STR(Scm_SetupSuccess, "Setup completed.", "設定が完了しました。")
MYE_STR(Scm_SetupFetchHint, "Connected. Fetch to inspect remote history.", "接続しました。Fetchしてリモートの履歴を確認してください。")
MYE_STR(Scm_SetupCancelled, "The operation was cancelled. Check the current settings before retrying.", "操作をキャンセルしました。現在の設定を確認してから再実行してください。")
MYE_STR(Scm_SetupTimeout, "The operation timed out. Check the network or authentication and retry.", "操作がタイムアウトしました。通信・認証状態を確認して再実行してください。")
MYE_STR(Scm_SetupGcmMissing, "Git Credential Manager is unavailable. Enable it in Git for Windows to use browser sign-in.", "Git Credential Managerが利用できません。ブラウザ認証を使うにはGit for Windowsで導入してください。")

// ---- M82b: NavMesh Surface の Inspector ----
MYE_STR(Insp_NavBake,        "Bake",            "ベイク")
MYE_STR(Insp_NavClear,       "Clear",           "クリア")
MYE_STR(Insp_NavCancel,      "Cancel",          "取り消し")
MYE_STR(Insp_NavBaking,      "Baking: %d / %d tiles", "ベイク中: %d / %d タイル")
MYE_STR(Insp_NavStateNone,   "Not baked",       "未ベイク")
MYE_STR(Insp_NavStateReady,  "Baked: %d tile(s), %d layer(s), %d polygon(s), %d KB",
                             "ベイク済み: タイル %d 枚、層 %d 枚、ポリゴン %d 枚、%d KB")
MYE_STR(Insp_NavStateBroken, "The referenced .mnav cannot be loaded. Bake again or clear it.",
                             "参照している .mnav を読み込めません。ベイクし直すかクリアしてください")
MYE_STR(Insp_NavLastBake,    "Last bake: %d triangle(s), %d ms", "前回のベイク: 三角形 %d 枚、%d ms")
MYE_STR(Insp_NavFailed,      "Bake failed: %s", "ベイクに失敗: %s")
MYE_STR(Insp_NavCancelled,   "Bake cancelled",  "ベイクを取り消しました")
MYE_STR(Insp_NavPlayModeDisabled,
        "Disabled while playing (Stop reverts the scene, discarding the new reference).",
        "再生中は無効です (Stop でシーンが巻き戻り、設定した参照が消えます)")

// ---- M82c: NavMesh Agent の Inspector ----
MYE_STR(Insp_NavAgentStatus,   "Status: %s (remaining %.2f m%s)", "状態: %s (残り %.2f m%s)")
MYE_STR(Insp_NavAgentPartial,  ", partial path", "、部分経路")
MYE_STR(Insp_NavSt_Idle,       "Idle",     "待機")
MYE_STR(Insp_NavSt_Moving,     "Moving",   "移動中")
MYE_STR(Insp_NavSt_Arrived,    "Arrived",  "到着")
MYE_STR(Insp_NavSt_NoPath,     "No path",  "経路なし")
MYE_STR(Insp_NavSt_OnLink,     "On link",  "リンク通過中")
MYE_STR(Insp_NavSt_Inactive,   "Inactive", "停止中")
MYE_STR(Insp_NavSt_Stuck,      "Stuck",    "詰まり")
MYE_STR(Insp_NavAgentNoCc,     "Needs a CharacterController: the agent stays inactive without it.",
                               "CharacterController が必要です。無いとエージェントは動きません")
MYE_STR(Insp_NavAgentRigidbody, "A Rigidbody disables the CharacterController: the agent stays inactive.",
                               "Rigidbody があると CharacterController が無効になり、エージェントは動きません")
MYE_STR(Insp_NavAgentBrain,    "AgentBrain also writes CharacterController.moveInput; the NavMeshAgent runs later and wins.",
                               "AgentBrain も CharacterController.moveInput を書きます。後に走る NavMeshAgent が勝ちます")
MYE_STR(Insp_NavAgentTypeUndefined, "(undefined id %d)", "(未定義の id %d)") // M84a
MYE_STR(Insp_SortingLayerUndefined, "(undefined id)", "(未定義の id)") // M94
MYE_STR(Insp_RenderGroupName, "Group", "グループ") // M109: RenderGroup の各ビット。"%s %d" で番号を後ろに付ける
MYE_STR(Insp_Sprite2DUnresolved, "Sprite not found: drawn as a magenta square.",
                               "スプライトが見つかりません。マゼンタの四角で描画されます") // M94
MYE_STR(Insp_Sprite2DSrgbOn, "The texture's .meta has sRGB = on: 2D sprites look darker. Set sRGB to auto/off.",
                               "テクスチャの .meta が sRGB = on です。2D スプライトが暗く出ます。sRGB を auto か off にしてください") // M94
MYE_STR(Insp_Sprite2DNormalSrgbOn, "The normal map texture's .meta has sRGB = on: normals get distorted. Set sRGB to auto/off.",
                               "法線マップのテクスチャの .meta が sRGB = on です。法線が歪みます。sRGB を auto か off にしてください") // M94
MYE_STR(Insp_Sprite2DMaterialNoSurface, "The material has no *.surface shader: drawn with the built-in sprite shader.",
                               "マテリアルが *.surface のシェーダを持たないため、内蔵のスプライトシェーダで描画されます") // M94
MYE_STR(Insp_Sprite2DMaterialNoSprite, "The shader has no sprite entry (include MyEngineSurfaceSprite.hlsli): drawn with the built-in sprite shader.",
                               "シェーダがスプライト用のエントリを持たない (MyEngineSurfaceSprite.hlsli を include していない) ため、内蔵のスプライトシェーダで描画されます") // M94
MYE_STR(Insp_Sprite2DMaterialFailed, "Shader error (%s): %s -- drawn with the built-in sprite shader.",
                               "シェーダーエラー (%s): %s -- 内蔵のスプライトシェーダで描画されます") // M94
MYE_STR(Insp_NavAgentTypeMissing, "Agent type id %d is not defined in Project Settings.",
                               "エージェント種別 id %d は Project Settings にありません")
MYE_STR(Insp_NavAgentTypeDiffers, "The agent size differs from the type '%s' in Project Settings. Bake copies the type's size.",
                               "エージェントの寸法が Project Settings の種別「%s」と違います。Bake で種別の寸法を写します")
MYE_STR(Insp_NavGroupInfo,     "%d surfaces have this agent type: they are baked together into one navigation mesh.",
                               "この種別の Surface は %d 個あり、まとめて 1 つのナビメッシュとして焼きます") // M84b
MYE_STR(Insp_NavGroupLeader,   "Cell, tile and area costs come from '%s', the first surface of this agent type.",
                               "セル・タイル・エリアのコストは、この種別の最初の Surface「%s」の値を使います")
MYE_STR(Insp_NavGroupStale,    "The surfaces of this agent type do not share one navigation mesh: bake again.",
                               "この種別の Surface が同じナビメッシュを指していません。もう一度ベイクしてください")
MYE_STR(Insp_NavNeedsRebake,   "The agent size or the link generation changed after the last bake: bake again.",
                               "前回のベイクの後にエージェントの寸法かリンクの生成の設定が変わりました。もう一度ベイクしてください")
MYE_STR(Insp_NavGeneratedLinks, "Generated links: %d",
                               "自動生成したリンク: %d 本")
MYE_STR(Insp_NavAgentNoSurface, "No NavMeshSurface has this agent type id.",
                               "このエージェント種別の NavMeshSurface がありません")
MYE_STR(Insp_NavAgentTooBig,   "The agent or its CharacterController is larger than the baked navigation mesh (radius %.2f / height %.2f): it may clip walls.",
                               "エージェントまたは CharacterController がベイクしたナビメッシュより大きい (半径 %.2f / 高さ %.2f) ため、壁に食い込む場合があります")
MYE_STR(Insp_NavAgentStepLow,  "CharacterController step (stepOffset x scale.y = %.2f m) is below the surface's Max Climb (%.2f m): paths can cross steps this agent cannot climb.",
                               "CharacterController の登れる段差 (%.2f m) が Surface の登れる段差 (%.2f m) より低いため、登れない段差を越える経路が作られます")

// ---- M82f: NavMesh Obstacle ----
MYE_STR(Insp_NavObstacleNoCarve, "Carve is off: this obstacle does not change the navigation mesh.",
                               "切り抜きが無効です。この障害物はナビメッシュを変えません")

// ---- M82g: NavMesh Modifier とエリア ----
MYE_STR(Insp_NavModifierArea,  "Area %d: %s", "エリア %d: %s")
MYE_STR(Insp_NavModifierBlocks, "Area 1 is Not Walkable: the box makes this part of the navigation mesh impassable.",
                               "エリア 1 は歩行不可です。この箱の範囲はナビメッシュ上で通れなくなります")
MYE_STR(Insp_NavAreaCosts,     "Area costs",  "エリアのコスト")
MYE_STR(Insp_NavAreaCostHint,  "1 = normal. Agents avoid areas with a higher cost; area names come from Project Settings.",
                               "1 が標準。高いほどエージェントが避けます。エリア名はプロジェクト設定で変えられます")
MYE_STR(Insp_NavAreaMask,      "Walkable areas", "歩けるエリア")

// ---- M82h: NavMesh Link ----
MYE_STR(Insp_NavLinkArea,      "Area %d: %s", "エリア %d: %s")
MYE_STR(Insp_NavLinkBlocked,   "Area 1 is Not Walkable: no agent uses this link.",
                               "エリア 1 は歩行不可です。このリンクはどのエージェントも使いません")
MYE_STR(Insp_NavLinkOneWay,    "One way: agents go from the entrance to the exit only.",
                               "片方向です。エージェントは入口から出口へだけ渡ります")
MYE_STR(Insp_NavLinkManual,    "Manual: the agent stops at the entrance with status OnLink until a script writes linkComplete = true on the agent.",
                               "Manual: エージェントは入口で止まって OnLink になり、スクリプトがエージェントの linkComplete に true を書くまで待ちます")
MYE_STR(Insp_NavLinkNoSurface, "The entrance is outside every NavMesh Surface: this link is not used.",
                               "入口がどの NavMesh Surface の範囲にも入っていません。このリンクは使われません")
MYE_STR(Insp_NavLinkExitFar,   "The exit is 2 or more tiles away from the entrance: it cannot be connected. Move the points closer (within one tile) or enlarge the tile size.",
                               "出口が入口のタイルから 2 枚以上離れていてつながりません。2 点を 1 タイルの内に近づけるか、タイルの大きさを広げてください")
MYE_STR(Insp_NavLinkCrossing,  "Crossing a link: entrance (%.2f, %.2f, %.2f) -> exit (%.2f, %.2f, %.2f)",
                               "リンクを渡り中: 入口 (%.2f, %.2f, %.2f) -> 出口 (%.2f, %.2f, %.2f)")

// ---- M82d: NavMesh Surface のセルサイズと実効の坂の上限 ----
MYE_STR(Insp_NavCellAuto,      "auto",   "自動")
MYE_STR(Insp_NavCellManual,    "manual", "手動")
MYE_STR(Insp_NavCellInfo,      "Cell size: %.3f m, height: %.3f m (%s) / effective max slope: %.1f deg",
                               "セルの大きさ: %.3f m、高さ: %.3f m (%s) / 実効の傾斜上限: %.1f 度")
MYE_STR(Insp_NavCellAtMinimum, "The cell size hit its minimum (0.05 m), so the effective max slope is below the setting. Raise Max Climb or Agent Radius, or lower Max Slope.",
                               "セルの大きさが下限 (0.05 m) に当たったため、実効の傾斜上限が設定を下回っています。登れる段差かエージェント半径を上げるか、登れる傾斜を下げてください")
MYE_STR(Insp_NavSlopeUnreachable, "Max Slope (%.0f deg) is above the effective limit (%.1f deg): steeper slopes are not walkable. Enable Auto Cell Size, raise Max Climb, or shrink the cell size.",
                               "登れる傾斜 (%.0f 度) が実効の上限 (%.1f 度) を超えています。それより急な坂は歩けません。セルの大きさの自動決定を有効にするか、登れる段差を上げるか、セルを小さくしてください")
MYE_STR(Insp_EditCollider, "Edit collider", "コライダーを編集")
MYE_STR(Insp_EditColliderUnsupported, "Select one sphere, box, capsule or 2D shape (with a shape asset) to edit.", "球・箱・カプセル・2D 形状 (形状アセット指定済み) を持つオブジェクトを1つ選択してください。")
MYE_STR(SceneView_EditingCollider, "Editing collider", "コライダー編集中")
MYE_STR(SceneView_SphereRotation, "Sphere rotation has no effect.", "球の回転操作は無効です。")
MYE_STR(SceneView_EditingPatrolPoint, "Editing patrol point (Esc: back to the entity gizmo)", "巡回点を編集中 (Esc でエンティティのギズモへ戻る)")

// ---- M83: AI の知覚 ----
MYE_STR(Insp_PercPerceived,    "Perceived", "知覚している相手")
MYE_STR(Insp_PercInSight,      "in sight", "見えている")
MYE_STR(Insp_PercNone,         "Nothing perceived. The list is written while playing.",
                               "知覚している相手はいません。一覧は Play 中に更新されます")
MYE_STR(Insp_PercUnknown,      "(unknown source)", "(名乗らない音源)")
MYE_STR(Insp_PercTicksAgo,     "ticks ago", "tick 前")
MYE_STR(Insp_PercSight,        "sight", "視覚")
MYE_STR(Insp_PercHearing,      "hearing", "聴覚")
MYE_STR(Insp_PercDamage,       "damage", "ダメージ")
MYE_STR(Insp_PercTouch,        "touch", "接触")
MYE_STR(Insp_PercPredicted,    "predicted", "予測位置")
MYE_STR(Insp_PercNoEar,        "Hearing mode is Acoustic but this entity has no AcousticListener: it hears nothing.",
                               "聴覚の方式が Acoustic ですが、このエンティティに AcousticListener がありません。何も聞こえません")
MYE_STR(Insp_PercNoStimulus,   "Only entities with AIStimulusSource can be seen or touched. Add one to the player and other targets.",
                               "見たり触れたりできるのは AIStimulusSource を持つエンティティだけです。プレイヤーなどの相手に付けてください")

// ---- M88: デバイス消失 (致命停止の通知。printf の書式には使わない) ----
MYE_STR(DevLost_Title,         "Graphics device lost", "グラフィックスデバイスが失われました")
MYE_STR(DevLost_Reason,        "The GPU device was removed or reset, so the application cannot continue and will close.",
                               "GPU デバイスが削除またはリセットされたため、続行できません。アプリケーションを終了します。")
MYE_STR(DevLost_Simulated,     "(simulated by --simulate-device-lost)", "(--simulate-device-lost による疑似発生です)")
MYE_STR(DevLost_PresentLabel,  "Present result", "Present の結果")
MYE_STR(DevLost_RemovedLabel,  "Device removed reason", "デバイス消失の理由")
MYE_STR(DevLost_SceneSaved,    "The scene you were editing was saved to this file (the original scene file was not changed):",
                               "編集中のシーンを次のファイルへ退避保存しました (元のシーンファイルは変更していません):")
MYE_STR(DevLost_SaveFailed,    "The scene could not be saved:", "シーンを退避保存できませんでした:")
MYE_STR(DevLost_FailStale,     "Recovery failed: old GPU objects are still in use (count):", "復旧に失敗しました: 旧デバイスのオブジェクトが残っています (個数):")
MYE_STR(DevLost_FailRecreate,  "Recovery failed: a new graphics device could not be created (attempts):", "復旧に失敗しました: 新しいデバイスを作成できませんでした (試行回数):")
MYE_STR(DevLost_FailRebuild,   "Recovery failed: graphics objects could not be rebuilt on the new device.", "復旧に失敗しました: 新しいデバイスで描画用オブジェクトを作り直せませんでした。")
MYE_STR(DevLost_FailTooOften,  "Recovery was not attempted: the device was lost too many times in a short period.", "短時間にデバイス消失が続いたため、復旧を試みませんでした。")
MYE_STR(Menu_SimulateDeviceLost, "Simulate Device Lost###Menu_SimulateDeviceLost", "デバイス消失を偽装###Menu_SimulateDeviceLost")
MYE_STR(DevLost_FailSimFatal,  "Recovery was skipped by --simulate-device-lost-fatal.", "--simulate-device-lost-fatal により復旧を行いませんでした。")

// ---- 起動スプラッシュ (Editor) ----
MYE_STR(Startup_EditorTag,     "EDITOR", "EDITOR")
MYE_STR(Startup_StageWindow,   "Preparing window...", "ウィンドウを準備中...")
MYE_STR(Startup_StageDevice,   "Initializing graphics...", "グラフィックスを初期化中...")
MYE_STR(Startup_StageShaders,  "Loading shaders...", "シェーダーを準備中...")
MYE_STR(Startup_StageRenderPaths, "Building render paths...", "描画パスを構築中...")
MYE_STR(Startup_StageUi,       "Initializing UI...", "UI を初期化中...")
MYE_STR(Startup_StageScripts,  "Loading scripts...", "スクリプトを読み込み中...")
MYE_STR(Startup_StageCSharp,   "Compiling C#...", "C# をコンパイル中...")
MYE_STR(Startup_StageAudio,    "Starting audio...", "オーディオを起動中...")
MYE_STR(Startup_StageAssets,   "Registering assets...", "アセットを登録中...")
MYE_STR(Startup_StageScene,    "Loading scene...", "シーンを読み込み中...")

// ---- M93: オンラインのロビー (Runtime の小窓。ホスト兼サーバ + P2P 中継 + 無線ボイス) ----
MYE_STR(Online_Window,         "Online###OnlineLobby",                 "オンライン###OnlineLobby")
MYE_STR(Online_Backend,        "service: %s   you: %s",               "サービス: %s   あなた: %s")
MYE_STR(Online_LoggingIn,      "Signing in...",                        "サインイン中...")
MYE_STR(Online_LoginFailed,    "Could not sign in: %s",                "サインインできませんでした: %s")
MYE_STR(Online_Host,           "Create a room###OnlineHost",           "部屋を作る###OnlineHost")
MYE_STR(Online_JoinCode,       "join code###OnlineJoinCode",           "参加コード###OnlineJoinCode")
MYE_STR(Online_Join,           "Join###OnlineJoin",                    "参加###OnlineJoin")
MYE_STR(Online_Creating,       "Creating the room...",                 "部屋を作っています...")
MYE_STR(Online_Joining,        "Joining the room...",                  "部屋に入っています...")
MYE_STR(Online_RoomCode,       "Room code: %s",                        "部屋のコード: %s")
MYE_STR(Online_CopyCode,       "Copy###OnlineCopyCode",                "コピー###OnlineCopyCode")
MYE_STR(Online_Members,        "Members (%u / %u)",                    "メンバー (%u / %u)")
MYE_STR(Online_OwnerMark,      "(host)",                               "(ホスト)")
MYE_STR(Online_YouMark,        "(you)",                                "(あなた)")
MYE_STR(Online_Speaking,       "speaking",                             "発話中")
MYE_STR(Online_Mute,           "mute",                                 "ミュート")
MYE_STR(Online_MicOn,          "Microphone: on###OnlineMicOn",         "マイク: オン###OnlineMicOn")
MYE_STR(Online_MicOff,         "Microphone: off###OnlineMicOff",       "マイク: オフ###OnlineMicOff")
MYE_STR(Online_PushToTalk,     "Push to talk: hold %s",                "押している間だけ送信: %s")
MYE_STR(Online_Leave,          "Leave###OnlineLeave",                  "退出###OnlineLeave")
MYE_STR(Online_Back,           "Back###OnlineBack",                    "戻る###OnlineBack")
MYE_STR(Online_SessionEnded,   "The game session has ended. Restart to play alone.", "ゲームのセッションが終わりました。1 人で遊ぶには再起動してください。")

// ---- M94e: スプライトエディタ窓 ----
MYE_STR(Win_SpriteEditor,      "Sprite Editor###SpriteEditor",         "スプライトエディター###SpriteEditor")
MYE_STR(Spr_NoTexture,         "Double-click a texture in the Assets window to edit its sprites.",
                               "アセット窓でテクスチャをダブルクリックすると、スプライトを編集できます。")
MYE_STR(Spr_Slice,             "Slice",                                "スライス")
MYE_STR(Spr_Type,              "Type",                                 "種類")
MYE_STR(Spr_TypeCellSize,      "Grid By Cell Size",                    "グリッド (セルサイズ)")
MYE_STR(Spr_TypeCellCount,     "Grid By Cell Count",                   "グリッド (セル数)")
MYE_STR(Spr_TypeAuto,          "Automatic",                            "自動")
MYE_STR(Spr_CellSize,          "Cell Size",                            "セルサイズ")
MYE_STR(Spr_CellCount,         "Column & Row",                         "列と行")
MYE_STR(Spr_Offset,            "Offset",                               "オフセット")
MYE_STR(Spr_Padding,           "Padding",                              "パディング")
MYE_STR(Spr_MinSize,           "Minimum Size",                         "最小サイズ")
MYE_STR(Spr_KeepEmpty,         "Keep Empty Rects",                     "空のセルを残す")
MYE_STR(Spr_Method,            "Method",                               "方式")
MYE_STR(Spr_MethodDelete,      "Delete Existing",                      "既存を削除")
MYE_STR(Spr_MethodSafe,        "Safe",                                 "安全 (重なる新規を捨てる)")
MYE_STR(Spr_Pivot,             "Pivot",                                "ピボット")
MYE_STR(Spr_PivotCustom,       "Custom",                               "カスタム")
MYE_STR(Spr_PivotCenter,       "Center",                               "中央")
MYE_STR(Spr_PivotTopLeft,      "Top Left",                             "左上")
MYE_STR(Spr_PivotTop,          "Top",                                  "上")
MYE_STR(Spr_PivotTopRight,     "Top Right",                            "右上")
MYE_STR(Spr_PivotLeft,         "Left",                                 "左")
MYE_STR(Spr_PivotRight,        "Right",                                "右")
MYE_STR(Spr_PivotBottomLeft,   "Bottom Left",                          "左下")
MYE_STR(Spr_PivotBottom,       "Bottom",                               "下")
MYE_STR(Spr_PivotBottomRight,  "Bottom Right",                         "右下")
MYE_STR(Spr_Undo,              "Undo###spr_undo",                      "元に戻す###spr_undo")
MYE_STR(Spr_Redo,              "Redo###spr_redo",                      "やり直す###spr_redo")
MYE_STR(Spr_Fit,               "Fit###spr_fit",                        "全体表示###spr_fit")
MYE_STR(Spr_Zoom,              "Zoom: x%g",                            "倍率: x%g")
MYE_STR(Spr_Name,              "Name",                                 "名前")
MYE_STR(Spr_Position,          "Position",                             "位置")
MYE_STR(Spr_Size,              "Size",                                 "サイズ")
MYE_STR(Spr_Border,            "Border (L B R T)",                     "ボーダー (左 下 右 上)")
MYE_STR(Spr_Sprites,           "Sprites (%d)",                         "スプライト (%d)")
MYE_STR(Spr_NoSelection,       "Select a rectangle, or drag on empty space to add one.",
                               "矩形を選ぶか、何もない所をドラッグして追加します。")
MYE_STR(Spr_Help,              "Wheel: zoom   Middle/Right drag: pan   Delete: remove   Ctrl+S: save",
                               "ホイール: 拡大縮小   中/右ドラッグ: 移動   Delete: 削除   Ctrl+S: 保存")
MYE_STR(Spr_StatusSliced,      "Sliced: %d sprite(s). Not saved yet.", "スライスしました: %d 個。まだ保存していません。")
MYE_STR(Spr_StatusNothing,     "No rectangles came out of these settings. The sprites are unchanged.",
                               "この設定では矩形が 1 つも得られませんでした。スプライトは変わっていません。")
MYE_STR(Spr_StatusSaved,       "Saved %d sprite(s) to the .meta.",     ".meta に %d 個のスプライトを保存しました。")
MYE_STR(Spr_StatusSaveFailed,  "Could not write the .meta.",           ".meta を書き込めませんでした。")
MYE_STR(Spr_StatusLoadFailed,  "Could not read the image.",            "画像を読み込めませんでした。")
MYE_STR(Spr_StatusNoPixels,    "Could not read the pixels for slicing.", "スライス用に画素を読み込めませんでした。")
MYE_STR(Spr_ModalTitle,        "Unsaved sprite changes###SpriteUnsaved", "スプライトの未保存の変更###SpriteUnsaved")
MYE_STR(Spr_ModalBody,         "'%s' has unsaved sprite changes.",     "'%s' のスプライトに未保存の変更があります。")
MYE_STR(Spr_ModalSave,         "Save and switch###spr_msave",          "保存して切り替える###spr_msave")
MYE_STR(Spr_ModalDiscard,      "Discard and switch###spr_mdiscard",    "破棄して切り替える###spr_mdiscard")
MYE_STR(Insp_OpenSpriteEditor, "Open Sprite Editor",                   "スプライトエディターを開く")
MYE_STR(Insp_SpriteFilter,     "Sprite Filter",                        "スプライトのフィルター")
MYE_STR(Insp_PixelsPerUnit,    "Pixels Per Unit",                      "1 ユニットあたりの画素数")
MYE_STR(GateB_SpriteEditorDirty, "the Sprite Editor has unsaved changes",
                                 "スプライトエディターに未保存の変更があります")

// ---- スプライト列クリップ (M94g) ----
MYE_STR(Asset_SpriteAnim,      "Sprite Animation",                     "スプライトアニメーション")
MYE_STR(Log_WriteSpriteAnimFail, "could not write sprite animation: %s",
                               "スプライトアニメーションを書き出せません: %s")
MYE_STR(Log_CreatedSpriteAnim, "created sprite animation: %s",
                               "スプライトアニメーションを作成しました: %s")
MYE_STR(SprAnim_Failed,        "(sprite animation parse failed)",      "(スプライトアニメーションを読めません)")
MYE_STR(SprAnim_Name,          "Name (event key)",                     "名前 (イベントのキー)")
MYE_STR(SprAnim_Length,        "Length: %d ticks, %d frames",          "長さ: %d tick、%d コマ")
MYE_STR(SprAnim_Frames,        "Frames",                               "コマ")
MYE_STR(SprAnim_AddFrame,      "Add Frame",                            "コマを追加")
MYE_STR(SprAnim_AddSlices,     "Add Slices Of...",                     "スライスをまとめて追加...")
MYE_STR(SprAnim_NoSlices,      "(no sliced textures)",                 "(スライス済みのテクスチャがありません)")
MYE_STR(SprAnim_Ticks,         "ticks",                                "tick")
MYE_STR(SprAnim_PreviewAt,     "tick %d / %d   frame %d",              "tick %d / %d   コマ %d")
MYE_STR(SprAnim_NoFrames,      "(no frames)",                          "(コマがありません)")
MYE_STR(SprAnim_Unresolved,    "(missing sprite)",                     "(スプライトが見つかりません)")
MYE_STR(Anim_SpriteAnim,       "sprite animation",                     "スプライトアニメーション")
MYE_STR(Anim_SpriteAnimName,   "Sprite Animation",                     "スプライトアニメーション")
MYE_STR(Anim_SpriteNone,       "(no sprite animations in the project)", "(プロジェクトにスプライトアニメーションがありません)")
MYE_STR(Anim_SpriteMissing,    "(not found)",                          "(見つかりません)")
MYE_STR(Anim_SpriteFrameNow,   "frame %d / %d",                        "コマ %d / %d")
MYE_STR(AnimPrev_NoSpriteStates, "This controller has no sprite animation states.",
                               "このコントローラにスプライトアニメーションのステートがありません")

// ---- 2D 形状 (M94h) ----
MYE_STR(Asset_Shape2D,         "2D Shape",                             "2D 形状")
MYE_STR(Log_WriteShape2DFail,  "could not write 2D shape: %s",         "2D 形状を書き出せません: %s")
MYE_STR(Log_CreatedShape2D,    "created 2D shape: %s",                 "2D 形状を作成しました: %s")
MYE_STR(Shape2D_Failed,        "(2D shape parse failed)",              "(2D 形状を読めません)")
MYE_STR(Shape2D_Usage,         "Set Collider.shape to Polygon2D or Edge2D and pick this asset as the mesh asset.",
                               "Collider の形状を 多角形2D か 辺2D にして、このアセットをメッシュアセットに指定します")
MYE_STR(Shape2D_Closed,        "Closed (Edge2D)",                      "閉じる (辺2D)")
MYE_STR(Shape2D_EdgeRadius,    "Edge Radius (Edge2D)",                 "辺の半厚 (辺2D)")
MYE_STR(Shape2D_Depth,         "Depth (z thickness)",                  "厚み (z 方向)")
MYE_STR(Shape2D_Points,        "Points (%d)",                          "点 (%d)")
MYE_STR(Shape2D_AddPoint,      "Add Point",                            "点を追加")
MYE_STR(Insp_Shape2DDynamicNote, "A Rigidbody uses the convex hull of the points: concave parts are filled in.",
                               "Rigidbody が付いた多角形は点の凸包で当たります (凹んだ部分は埋まります)")
MYE_STR(Insp_Shape2DEdgeNote,  "Edge2D is static only: it is ignored on a Rigidbody entity.",
                               "辺2D は静的専用です (Rigidbody が付いたエンティティでは無視されます)")
MYE_STR(Insp_Shape2DUnresolved, "2D shape asset not found: the collider has no effect.",
                               "2D 形状アセットが見つかりません (コライダーは無効です)")
MYE_STR(SceneView_EditingShape2D, "Editing 2D shape: drag a point / click an edge to add / Delete to remove / Esc to leave",
                               "2D 形状を編集中: 点をドラッグ / 辺をクリックで追加 / Delete で削除 / Esc で終了")
MYE_STR(SceneView_EditingLine2D, "Editing Line 2D: drag the point / click an edge to add / Delete to remove / Esc to leave",
                               "2D 折れ線を編集中: 点をドラッグ / 辺をクリックで追加 / Delete で削除 / Esc で終了") // M94r

// ---- スプライトシェイプ (M94s) ----
MYE_STR(Asset_SpriteShape,     "Sprite Shape",                         "スプライトシェイプ")
MYE_STR(Log_WriteSpriteShapeFail, "could not write sprite shape: %s",  "スプライトシェイプを書き出せません: %s")
MYE_STR(Log_CreatedSpriteShape, "created sprite shape: %s",            "スプライトシェイプを作成しました: %s")
MYE_STR(SpriteShape_Failed,    "(sprite shape parse failed)",          "(スプライトシェイプを読めません)")
MYE_STR(SpriteShape_Usage,     "Edge sprites are laid along the outline by the angle of each span's outward normal (0 = up, positive = counter-clockwise); the first matching edge wins. Pick this asset as SpriteShape2D.profile.",
                               "縁のスプライトは、輪郭の各区間の外向き法線の角度 (上 = 0、反時計回りが正) で選んで敷きます。先に一致した縁が優先です。SpriteShape2D の「プロファイル」にこのアセットを指定します。")
MYE_STR(SpriteShape_Fill,      "Fill sprite",                          "塗りのスプライト")
MYE_STR(SpriteShape_Height,    "Edge height",                          "縁の厚み")
MYE_STR(SpriteShape_Edges,     "Edges (%d)",                           "縁 (%d)")
MYE_STR(SpriteShape_AddEdge,   "Add Edge",                             "縁を追加")
MYE_STR(SpriteShape_AngleFrom, "From (deg)",                           "開始角 (度)")
MYE_STR(SpriteShape_AngleTo,   "To (deg)",                             "終了角 (度)")
MYE_STR(Insp_SpriteShapeNoProfile, "No profile: nothing is drawn (the collider still works).",
                               "プロファイルが未設定です (描画されません。コライダーは有効です)")
MYE_STR(SceneView_EditingSpriteShape, "Editing sprite shape: drag a point / click an edge to add / Delete to remove / Esc to leave",
                               "スプライトシェイプを編集中: 点をドラッグ / 辺をクリックで追加 / Delete で削除 / Esc で終了")

// ---- 2D ジョイント / エフェクター (M94t) ----
MYE_STR(Insp_Joint2DAxis,      "2D (Z axis)",
                               "2D (Z 軸)")
MYE_STR(Insp_Joint2DAxisHint,  "Hinge: axis = Z / Slider: axis = X (for plane2D bodies)",
                               "Hinge は軸を Z、Slider は軸を X にします (plane2D の剛体用)")
MYE_STR(Insp_Effector2DNoCollider, "No Collider on this entity: the effector has no region and does nothing.",
                               "このエンティティに Collider がありません (領域が無いので何も起きません)")
MYE_STR(Insp_Effector2DSurfaceTrigger, "Surface needs a solid (non-trigger) Collider that is static or kinematic.",
                               "Surface はトリガーでない静的 / kinematic の Collider が必要です")
MYE_STR(Insp_Effector2DNote,   "Affects plane2D dynamic rigidbodies overlapping the Collider (Surface: touching it).",
                               "Collider に重なった plane2D の動的剛体に効きます (Surface は接触している剛体)")

// ---- 2D カメラ (M94v) ----
MYE_STR(Insp_Camera2DFollowParented, "This camera has a parent: its local position is written without undoing the parent's transform. Keep it a root entity.",
                               "このカメラには親があります。親の変換を戻さずにローカル位置を書くので、ルートに置いてください")
MYE_STR(Insp_Camera2DFollowNote, "Bounds keep the view inside using Camera.orthoSize x Bounds Aspect, never the real window size. Needs an orthographic Camera.",
                               "境界は Camera.orthoSize と境界のアスペクト比で視野を収めます (実際のウィンドウ寸法は見ません)。正射影の Camera が要ります")
MYE_STR(Insp_PixelPerfectNoCamera, "Needs an orthographic Camera on this entity (it is also the primary camera).",
                               "このエンティティに正射影の Camera が必要です (主カメラであること)")
MYE_STR(Insp_PixelPerfectNoView, "No Game View frame has been rendered with this camera yet.",
                               "このカメラでまだゲームビューを描いていません")
MYE_STR(Insp_PixelPerfectValues, "Game View now: zoom %d / render %d x %d px / orthoSize %.4f (Camera.orthoSize is ignored)",
                               "現在のゲームビュー: 拡大率 %d / 描画 %d x %d px / orthoSize %.4f (Camera.orthoSize は無視)")
MYE_STR(Insp_PixelPerfectNote, "With Upscale RT on, TAA and FXAA are turned off and UI draws at full resolution.",
                               "低解像度 RT に描くときは TAA と FXAA が止まります。UI はフル解像度で描かれます")

// ---- タイルパレット / タイルマップ (M94j) ----
MYE_STR(Asset_TilePalette,     "Tile Palette",                         "タイルパレット")
MYE_STR(Asset_Tilemap,         "Tilemap",                              "タイルマップ")
MYE_STR(Log_WriteTilePaletteFail, "could not write tile palette: %s",  "タイルパレットを書き出せません: %s")
MYE_STR(Log_CreatedTilePalette, "created tile palette: %s",            "タイルパレットを作成しました: %s")
MYE_STR(Log_WriteTilemapFail,  "could not write tilemap: %s",          "タイルマップを書き出せません: %s")
MYE_STR(Log_CreatedTilemap,    "created tilemap: %s",                  "タイルマップを作成しました: %s")
MYE_STR(Log_WriteTerrainFail,  "could not write terrain: %s",            "地形アセットを書き出せません: %s")
MYE_STR(Log_CreatedTerrain,    "created terrain: %s",                  "地形アセットを作成しました: %s")
MYE_STR(Log_TerrainSourceTooLong, "terrain source path exceeds 63 bytes: %s",
                                   "地形 source のパスが 63 バイトを超えています: %s")
MYE_STR(Tilemap_Failed,        "(tile asset not loaded)",              "(タイルアセットを読めません)")
MYE_STR(Tilemap_Summary,       "Layers: %d / Chunks: %d / Extent: %d x %d cells / Cell size: %.2f x %.2f",
                               "レイヤー: %d / チャンク: %d / 範囲: %d x %d セル / セル寸法: %.2f x %.2f")
MYE_STR(Tilemap_Palette,       "Palette: %s",                          "パレット: %s")
MYE_STR(Tilemap_PaletteMissing, "(palette not found)",                 "(パレットが見つかりません)")
MYE_STR(TilePalette_Summary,   "Tiles: %d",                            "タイル: %d 種")
MYE_STR(Insp_TilemapUnresolved, "Tilemap asset not found: nothing is drawn.",
                               "タイルマップのアセットが見つかりません (何も描かれません)")
MYE_STR(Insp_TilemapNote,      "The origin is the entity's world position (cell (0, 0) is its lower left). World rotation and scale are ignored.",
                               "原点はエンティティのワールド位置です (セル (0, 0) の左下)。ワールドの回転とスケールは無視されます")
// ---- タイルパレット窓 (M94l) ----
MYE_STR(Win_TilePalette,       "Tile Palette###TilePalette",           "タイルパレット###TilePalette")
MYE_STR(TilePal_NoTarget,      "(select a Tilemap)",                   "(Tilemap を選択)")
MYE_STR(TilePal_Layer,         "Layer###tp_layer",                     "レイヤー###tp_layer")
MYE_STR(TilePal_ToolSelect,    "Select (S)###tp_select",               "選択 (S)###tp_select")
MYE_STR(TilePal_ToolBrush,     "Brush (B)###tp_brush",                 "ブラシ (B)###tp_brush")
MYE_STR(TilePal_ToolErase,     "Erase (D)###tp_erase",                 "消去 (D)###tp_erase")
MYE_STR(TilePal_ToolFill,      "Fill (G)###tp_fill",                   "塗り潰し (G)###tp_fill")
MYE_STR(TilePal_ToolRect,      "Rect (U)###tp_rect",                   "矩形 (U)###tp_rect")
MYE_STR(TilePal_ToolPick,      "Pick (I)###tp_pick",                   "ピック (I)###tp_pick")
MYE_STR(TilePal_FlipX,         "Flip X###tp_fx",                       "左右反転###tp_fx")
MYE_STR(TilePal_FlipY,         "Flip Y###tp_fy",                       "上下反転###tp_fy")
MYE_STR(TilePal_Rotate,        "Rotate 90###tp_rot",                   "90 度回転###tp_rot")
MYE_STR(TilePal_SceneEdit,     "Paint in Scene View###tp_scene",       "Scene View で塗る###tp_scene")
MYE_STR(TilePal_NoPalette,     "(this tilemap has no palette)",        "(このタイルマップにはパレットがありません)")
MYE_STR(TilePal_PaletteEmpty,  "(the palette has no tiles)",           "(パレットにタイルがありません)")
MYE_STR(TilePal_Play,          "Editing is disabled while playing. Stop first; during play, tiles change only through scripts.",
                               "Play 中は編集できません。停止してから編集してください (Play 中のタイル変更はスクリプトだけです)")
MYE_STR(TilePal_Need2D,        "Turn on the 2D mode of the Scene View to paint.",
                               "塗るには Scene View の 2D モードを ON にしてください")
MYE_STR(TilePal_Help,          "Click / drag in the Scene View. Ctrl+S: save   Ctrl+Z: undo   Delete: erase selection (Esc: deselect)",
                               "Scene View をクリック / ドラッグ。Ctrl+S: 保存   Ctrl+Z: 元に戻す   Delete: 選択範囲を消去 (Esc: 選択を外す)")
MYE_STR(TilePal_StatusSaved,   "Saved the tilemap.",                   "タイルマップを保存しました。")
MYE_STR(TilePal_StatusSaveFailed, "Could not write the tilemap.",      "タイルマップを書き込めませんでした。")
MYE_STR(TilePal_StatusTooLarge, "The area is too large to fill (limit: 65536 cells for Fill, 262144 for Rect). Nothing was changed.",
                               "範囲が広すぎて塗れません (塗り潰しは 65536 セル、矩形は 262144 セルまで)。何も変えていません。")
MYE_STR(TilePal_StatusNoTile,  "Pick a tile from the list first.",     "先に一覧からタイルを選んでください。")
MYE_STR(TilePal_ModalTitle,    "Unsaved tilemap changes###TileUnsaved", "タイルマップの未保存の変更###TileUnsaved")
MYE_STR(TilePal_ModalBody,     "This tilemap has unsaved changes:",    "このタイルマップに未保存の変更があります:")
MYE_STR(TilePal_ModalSave,     "Save and switch###tp_msave",           "保存して切り替える###tp_msave")
MYE_STR(TilePal_ModalDiscard,  "Discard and switch###tp_mdiscard",     "破棄して切り替える###tp_mdiscard")
// ---- タイルパレット窓: レイヤーとタイルの編集 (M94m) ----
MYE_STR(TilePal_StatusPaletteSaved, "Saved the tile palette.",           "タイルパレットを保存しました。")
MYE_STR(TilePal_StatusPaletteSaveFailed, "Could not write the tile palette.", "タイルパレットを書き込めませんでした。")
MYE_STR(TilePal_Layers,        "Layers###tp_layers_hdr",               "レイヤー###tp_layers_hdr")
MYE_STR(TilePal_LayerAdd,      "Add Layer###tp_ladd",                  "レイヤーを追加###tp_ladd")
MYE_STR(TilePal_LayerRemove,   "Remove###tp_lrem",                     "削除###tp_lrem")
MYE_STR(TilePal_LayerUp,       "Up###tp_lup",                          "上へ###tp_lup")
MYE_STR(TilePal_LayerDown,     "Down###tp_ldown",                      "下へ###tp_ldown")
MYE_STR(TilePal_LayerName,     "Name###tp_lname",                      "名前###tp_lname")
MYE_STR(TilePal_LayerSorting,  "Sorting Layer###tp_lsort",             "ソート層###tp_lsort")
MYE_STR(TilePal_LayerOrder,    "Order in Layer###tp_lorder",           "層内の順序###tp_lorder")
MYE_STR(TilePal_LayerCollision, "Collision###tp_lcol",                 "衝突###tp_lcol")
MYE_STR(TilePal_LayerNewName,  "Layer",                                "レイヤー")
MYE_STR(TilePal_LayerHelp,     "Up to 8 layers. Layers are listed from the back; Sorting Layer / Order decide the draw order.",
                               "レイヤーは最大 8 枚です。一覧は配列の順で、描画順はソート層と層内の順序が決めます。")
MYE_STR(TilePal_SortingUndefined, "(undefined)",                       "(未定義)")
MYE_STR(TilePal_Tiles,         "Tiles###tp_tiles_hdr",                 "タイル###tp_tiles_hdr")
MYE_STR(TilePal_AddFromSprite, "Add Tile from Sprite...###tp_addspr",  "スプライトからタイルを追加...###tp_addspr")
MYE_STR(TilePal_AddFromTexture, "Add All Slices of a Texture...###tp_addtex", "テクスチャの全スライスを追加...###tp_addtex")
MYE_STR(TilePal_RemoveTile,    "Remove Tile###tp_remtile",             "タイルを削除###tp_remtile")
MYE_STR(TilePal_NoSlices,      "(no sliced textures)",                 "(スライス済みのテクスチャがありません)")
MYE_STR(TilePal_TileInspector, "Selected Tile###tp_tinsp",             "選択中のタイル###tp_tinsp")
MYE_STR(TilePal_TileNone,      "Select a tile in the list.",           "一覧からタイルを選んでください。")
MYE_STR(TilePal_TileName,      "Name###tp_tname",                      "名前###tp_tname")
MYE_STR(TilePal_TileSprite,    "Sprite",                               "スプライト")
MYE_STR(TilePal_TileCollider,  "Collider###tp_tcol",                   "衝突###tp_tcol")
MYE_STR(TilePal_ColNone,       "None",                                 "なし")
MYE_STR(TilePal_ColGrid,       "Grid (merged boxes)",                  "グリッド (箱を結合)")
MYE_STR(TilePal_TileOneWay,    "One Way###tp_toneway",                 "一方通行###tp_toneway")
MYE_STR(TilePal_TileHp,        "HP (0 = unbreakable)###tp_thp",        "HP (0 = 壊れない)###tp_thp")
MYE_STR(TilePal_TileDestroyed, "Destroyed Tile###tp_tdest",            "壊れた後のタイル###tp_tdest")
MYE_STR(TilePal_TileEffect,    "Destroy Effect###tp_teff",             "破壊エフェクト###tp_teff")
MYE_STR(TilePal_RuleOn,        "Rule Tile###tp_trule",                 "ルールタイル###tp_trule")
MYE_STR(TilePal_RuleHelp,      "The first variant whose neighbors match is drawn. Click a cell: x = the same tile, o = empty, . = any (the center is this tile).",
                               "隣接が合う最初の変種が描かれます。マスをクリックで切り替え: x = 同じタイル、o = 空、. = 任意 (中央はこのタイル)。")
MYE_STR(TilePal_RuleAdd,       "Add Variant###tp_radd",                "変種を追加###tp_radd")
MYE_STR(TilePal_AnimOn,        "Animated Tile###tp_tanim",             "アニメーションタイル###tp_tanim")
MYE_STR(TilePal_AnimHelp,      "The frame is the tick divided by ticks per frame, modulo the frame count. An animated tile ignores the rule and the sprite.",
                               "コマは「tick ÷ 1 コマの tick 数」をコマ数で割った余りで決まります。アニメーションタイルではルールと既定のスプライトは使われません。")
MYE_STR(TilePal_AnimTicks,     "Ticks per Frame###tp_tticks",          "1 コマの tick 数###tp_tticks")
MYE_STR(TilePal_AnimAdd,       "Add Frame###tp_fadd",                  "コマを追加###tp_fadd")
MYE_STR(Insp_OpenTilePalette,  "Open Tile Palette",                    "タイルパレットを開く")
MYE_STR(GateB_TilePaletteDirty, "the Tile Palette has unsaved changes",
                                "タイルパレットに未保存の変更があります")

// ---- M95 ----
MYE_STR(Anim_CanInterrupt,     "canInterrupt", "割り込み可")
// ---- 手触り (M94、ADR-035) ----
MYE_STR(Asset_Feel,           "Feel Preset",         "手触りプリセット")
MYE_STR(Log_WriteFeelFail,    "could not write feel preset", "手触りプリセットを書き出せません")
MYE_STR(Log_CreatedFeel,      "created feel preset", "手触りプリセットを作成しました")
MYE_STR(Feel_Failed,          "Could not read this feel preset.",
                              "この手触りプリセットを読み込めません。")
MYE_STR(Feel_Note,            "Time values change the simulation. Shake, kick, rumble and the screen pulse are presentation only, and intensity scales only them.",
                              "時間の値はシミュレーションを変えます。揺れ・キック・振動・画面効果は表示だけで、強さはこれらにだけ掛かります。")
MYE_STR(Feel_SecTime,         "Time (affects the simulation)", "時間 (シミュレーションに効く)")
MYE_STR(Feel_HitStop,         "Hit-stop (ticks)",    "ヒットストップ (tick)")
MYE_STR(Feel_SlowPercent,     "Slow-motion speed (%)", "スローの速さ (%)")
MYE_STR(Feel_SlowHold,        "Slow hold (ticks)",   "スローを保つ (tick)")
MYE_STR(Feel_SlowRecover,     "Recover (ticks)",     "戻るまで (tick)")
MYE_STR(Feel_SlowEase,        "Recover curve",       "戻り方")
MYE_STR(Feel_SecShake,        "Camera shake",        "カメラの揺れ")
MYE_STR(Feel_Duration,        "Duration (ticks)",    "持続 (tick)")
MYE_STR(Feel_ShakePos,        "Position amplitude (m)", "位置の振幅 (m)")
MYE_STR(Feel_ShakeRot,        "Rotation amplitude (deg)", "回転の振幅 (度)")
MYE_STR(Feel_ShakeFreq,       "Frequency (Hz)",      "速さ (Hz)")
MYE_STR(Feel_Envelope,        "Envelope",            "強さの変化")
MYE_STR(Feel_SecKick,         "Camera kick",         "カメラのキック")
MYE_STR(Feel_KickOffset,      "Push (m, camera space)", "押し出し (m、カメラ空間)")
MYE_STR(Feel_KickPitch,       "Pitch up (deg)",      "跳ね上げ (度)")
MYE_STR(Feel_KickFov,         "FOV change (deg)",    "画角の変化 (度)")
MYE_STR(Feel_Curve,           "Curve",               "カーブ")
MYE_STR(Feel_SecRumble,       "Pad rumble",          "パッドの振動")
MYE_STR(Feel_RumbleLow,       "Low-frequency motor", "低周波モーター")
MYE_STR(Feel_RumbleHigh,      "High-frequency motor", "高周波モーター")
MYE_STR(Feel_SecFlash,        "Screen pulse",        "画面効果のパルス")
MYE_STR(Feel_FlashVignette,   "Vignette",            "周辺減光")
MYE_STR(Feel_FlashChroma,     "Chromatic aberration", "色収差")
MYE_STR(Feel_FlashExposure,   "Exposure (+ratio)",   "露出 (倍率の加算)")
MYE_STR(Feel_FlashSaturation, "Saturation (+)",      "彩度 (加算)")
MYE_STR(Feel_FlashColor,      "Flash colour (a = weight)", "フラッシュ色 (a = 重み)")
MYE_STR(Feel_CurveMode,       "Mode",                "方式")
MYE_STR(Feel_CurvePreset,     "Preset",              "プリセット")
MYE_STR(Feel_CurveCustom,     "Custom",              "カスタム")
MYE_STR(Feel_CurveEase,       "Ease",                "イージング")
MYE_STR(Feel_CurveFrom,       "From",                "始め")
MYE_STR(Feel_CurveTo,         "To",                  "終わり")
MYE_STR(Feel_CurveParam,      "Overshoot",           "行き過ぎ量")
MYE_STR(Feel_CurveKey,        "Key (t, value)",      "制御点 (時刻, 値)")
MYE_STR(Feel_CurveTangents,   "Tangents (in, out)",  "接線 (入, 出)")
MYE_STR(Feel_CurveAutoTangents, "Smooth tangents",   "接線をなめらかに")
MYE_STR(Feel_CurveHelp,       "Drag: move / Double-click: add / Right-click: delete",
                              "ドラッグ: 動かす / ダブルクリック: 足す / 右クリック: 消す")
MYE_STR(Feel_Preview,         "Preview",             "プレビュー")
MYE_STR(Feel_PreviewTip,      "Plays this preset's shake, kick, rumble and screen pulse as currently edited. Hit-stop and slow motion are not previewed (they change the simulation): play them from a script or a FeelTrigger. Only available while playing.",
                              "編集中の内容のまま、揺れ・キック・振動・画面効果を鳴らします。ヒットストップとスローはシミュレーションを変えるのでプレビューしません (スクリプトか FeelTrigger から鳴らして確かめる)。Play 中だけ使えます。")
MYE_STR(Feel_Unsaved,         "Unsaved changes",     "未保存の変更あり")
MYE_STR(Win_FeelMonitor,      "Feel Monitor###Feel Monitor", "手触りモニタ###Feel Monitor")
MYE_STR(FeelMon_MuteCamera,   "Mute camera shake in the editor", "エディタではカメラの揺れを切る")
MYE_STR(FeelMon_Time,         "Time effects",        "時間効果")
MYE_STR(FeelMon_RecoverLeft,  "Recover left (ticks)", "戻りの残り (tick)")
MYE_STR(FeelMon_BaseScale,    "Base time scale (%)", "基本の速さ (%)")
MYE_STR(FeelMon_Playing,      "Playing",             "再生中")
MYE_STR(FeelMon_None,         "Nothing is playing.", "何も鳴っていない。")
MYE_STR(FeelMon_FromCode,     "(code)",              "(コード)")
MYE_STR(FeelMon_ColSource,    "Source",              "出所")
MYE_STR(FeelMon_ColIntensity, "Intensity",           "強さ")
MYE_STR(FeelMon_ColAge,       "Age / length",        "経過 / 持続")
MYE_STR(FeelMon_ColChannels,  "Channels",            "チャネル")
MYE_STR(FeelMon_Output,       "Output now",          "いまの出力")
MYE_STR(FeelMon_CamOffset,    "Camera offset (m)",   "カメラのずらし (m)")
MYE_STR(FeelMon_CamRot,       "Camera rotation (deg)", "カメラの回転 (度)")
MYE_STR(FeelMon_FlashWeight,  "Flash weight",        "フラッシュの重み")
MYE_STR(FeelMon_Buffer,       "Input buffer (lane 0)", "先行入力 (レーン 0)")
MYE_STR(FeelMon_BufOpen,      "open",                "受付中")
MYE_STR(FeelMon_BufClosed,    "closed, window",      "閉、窓")
MYE_STR(FeelMon_NoBuffer,     "No action has bufferTicks (Project Settings > Input).",
                              "bufferTicks を持つアクションが無い (Project Settings > 入力)。")
MYE_STR(FeelMon_Tuning,       "Tuning",              "調整")
MYE_STR(FeelMon_TuningHint,   "Right-click a numeric field in the Inspector and choose \"Add to Feel Monitor\" to edit it here.",
                              "Inspector の数値の欄を右クリックして「手触りモニタに追加」を選ぶと、ここで値を変えられる。")
MYE_STR(FeelMon_PinMissing,   "(not found in this scene)", "(このシーンに見つからない)")
MYE_STR(FeelMon_PinRemove,    "Remove from the Feel Monitor", "手触りモニタから外す")

// ---- TwoBoneIK の自動設定 ----
MYE_STR(Insp_IkJointNone,     "(none)",                "(未設定)")
MYE_STR(Insp_IkPelvisAuto,    "(first joint without a parent)", "(親の無い最初のジョイント)")
MYE_STR(Insp_IkNoSkin,        "No skinned model on this entity: joints are typed by name and auto setup is unavailable.",
                              "このエンティティの SkinnedMesh のモデルが引けません (ジョイントは名前の手入力、自動設定は使えません)")
MYE_STR(Insp_IkAutoSetup,     "Auto Setup",            "自動設定")
MYE_STR(Insp_IkAutoSetupHint, "Fills empty chains: feet = ground, hands = position with weight 0 and a target child.",
                              "空いている鎖を埋めます (足 = 接地、手 = 位置・重み 0 と目標の子)")
MYE_STR(Insp_IkLimbHandL,     "left hand",             "左手")
MYE_STR(Insp_IkLimbHandR,     "right hand",            "右手")
MYE_STR(Insp_IkLimbFootL,     "left foot",             "左足")
MYE_STR(Insp_IkLimbFootR,     "right foot",            "右足")
MYE_STR(Insp_IkLimbMissing,   "Not found by joint name: %s (pick the end joint by hand).",
                              "骨名から見つからない手足: %s (先端ジョイントを手で選んでください)")

// ---- AI Changes 窓 と DiffView (M104k) ----
// 数や名前を文の途中へ差し込む文面は持たない (変換指定子なし)。「ラベル: 値」の形で、値はコードが足す
MYE_STR(Win_AiChanges,        "AI Changes###AiChanges",                "AI の変更###AiChanges")
MYE_STR(DiffView_EolOnly,     "line-ending change only",               "改行だけの変更")
MYE_STR(DiffView_Oversize,    "Too large to show here",                "大きすぎてここでは表示できない")
MYE_STR(AiChg_StateDisabled,  "Change tracking is off. Turn it on below to record changes to this project's files.",
                              "変更の追跡は無効です。下のチェックを入れると、このプロジェクトのファイルの変更を記録します。")
MYE_STR(AiChg_StateNoProject, "Open a project to track its changes.", "プロジェクトを開くと変更を追跡できます。")
MYE_STR(AiChg_StateNonInteractive, "Tracking does not run in automated launches (self-test, screenshot, replay).",
                              "自動実行の起動 (自己テスト・スクリーンショット・リプレイ) では追跡しません。")
MYE_STR(AiChg_StateConnecting, "Connecting to the tracking service...", "追跡サービスへ接続しています...")
MYE_STR(AiChg_StateReady,     "Tracking is running.",                  "追跡中です。")
MYE_STR(AiChg_StateNoService, "mye_track.exe was not found next to the editor. Build it with tools\\build_track.bat, then toggle tracking off and on to search again.",
                              "エディタの隣に mye_track.exe が見つかりません。tools\\build_track.bat で作ったあと、追跡を一度切って入れ直すと探し直します。")
MYE_STR(AiChg_StateProtoMismatch, "The running service speaks a different protocol version. End mye_track.exe and toggle tracking off and on.",
                              "動いているサービスのプロトコルの版が違います。mye_track.exe を終了して、追跡を切って入れ直してください。")
MYE_STR(AiChg_StateWrongProject, "The service that answered belongs to another project.",
                              "応答したサービスは別のプロジェクトのものです。")
MYE_STR(AiChg_StateDbDegraded, "The service cannot write its database, so recording is paused. Reason",
                              "サービスがデータベースへ書けないため、記録が止まっています。理由")
MYE_STR(AiChg_StateDisconnected, "Lost the connection to the service. Reconnecting...",
                              "サービスとの接続が切れました。再接続しています...")
MYE_STR(AiChg_StatBaseline,   "Baseline scan",                         "最初の走査")
MYE_STR(AiChg_StatBaselineDone, "done",                                "完了")
MYE_STR(AiChg_StatFiles,      "files",                                 "ファイル")
MYE_STR(AiChg_StatTracked,    "Tracked files",                         "追跡中のファイル")
MYE_STR(AiChg_StatBlobs,      "Stored content",                        "保存した内容")
MYE_STR(AiChg_StatBlobCount,  "copies",                                "件")
MYE_STR(AiChg_StatGaps,       "Gaps in coverage",                      "取りこぼしの区間")
MYE_STR(AiChg_StatWatchFallback, "Watching the whole project as one root (finer watches were dropped).",
                              "監視をプロジェクト全体の 1 本へ戻しています (細かい監視を外しました)。")
MYE_STR(AiChg_Enable,         "Track changes in this project",         "このプロジェクトの変更を追跡する")
MYE_STR(AiChg_EnableNote,     "Turning this off only closes the editor's connection; the service keeps running and recording.",
                              "切っても、エディタの接続を閉じるだけです。サービスは止まらず、記録を続けます。")
MYE_STR(AiChg_NonInteractiveNote, "This launch cannot track changes, so the switch has no effect.",
                              "この起動では追跡できないため、切り替えは効きません。")
MYE_STR(AiChg_ConfirmTitle,   "Turn on change tracking?###AiChgConfirm", "変更の追跡を有効にしますか?###AiChgConfirm")
MYE_STR(AiChg_ConfirmBody,    "The first scan copies the contents of the project's files into .mye\\ai_changes\\blobs\\ so changes can be compared and restored later. Large projects need a lot of disk space; the actual total is shown here once tracking is running. A background service (mye_track.exe) keeps recording even after the editor closes.",
                              "最初の走査で、プロジェクトのファイルの内容を .mye\\ai_changes\\blobs\\ へ複製します (変更の比較と復元のため)。大きいプロジェクトではディスクを多く使います。実際の総量は、追跡が動き出したあとこの窓に出ます。バックグラウンドのサービス (mye_track.exe) は、エディタを閉じても記録を続けます。")
MYE_STR(AiChg_ConfirmOk,      "Turn on",                               "有効にする")
MYE_STR(AiChg_Sessions,       "Sessions",                              "セッション")
MYE_STR(AiChg_AllChanges,     "All changes",                           "すべての変更")
MYE_STR(AiChg_UncertainScope, "Without a session (unknown / inferred)", "セッションなし (不明 / 推定)")
MYE_STR(AiChg_SessionChanges, "changes",                               "件の変更")
MYE_STR(AiChg_SessionHostTerminal, "Integrated terminal",              "統合ターミナル")
MYE_STR(AiChg_SessionHostTerminalHere, "Integrated terminal (this editor)", "統合ターミナル (このエディタ)")
MYE_STR(AiChg_SessionRunning, "running",                               "実行中")
MYE_STR(AiChg_SessionFinished, "finished",                             "終了")
MYE_STR(AiChg_SessionInterrupted, "interrupted",                       "中断")
MYE_STR(AiChg_NoSessions,     "No AI sessions yet.",                   "AI のセッションはまだありません。")
MYE_STR(AiChg_Changes,        "Changes",                               "変更")
MYE_STR(AiChg_NoChanges,      "No changes recorded yet.",              "記録された変更はまだありません。")
MYE_STR(AiChg_ListIncomplete, "The first scan is still running, so this list may be incomplete.",
                              "最初の走査の最中なので、この一覧は不完全かもしれません。")
MYE_STR(AiChg_LoadMore,       "Load more",                             "続きを読み込む")
MYE_STR(AiChg_SectionMain,    "AI changes (verified / claimed)",       "AI の変更 (検証済み / 申告あり)")
MYE_STR(AiChg_SectionUncertain, "Unknown / inferred (author not confirmed)", "不明 / 推定 (書いた主体は未確認)")
MYE_STR(AiChg_MixSections,    "Mix unknown / inferred into one list",  "不明 / 推定を 1 つの一覧に混ぜる")
MYE_STR(AiChg_SectionEditor,  "Editor / restore changes (made by you, not by an AI)", "エディタ / 復元による変更 (AI ではなく利用者の操作)")
MYE_STR(AiChg_EditorHidden,   "changes saved in the editor or by a restore are hidden", "件のエディタ保存・復元の変更は非表示です")
MYE_STR(AiChg_ShowEditor,     "Show changes saved in the editor or made by a restore", "エディタで保存した変更・復元による変更を表示する")
MYE_STR(AiChg_FilterPath,     "Path",                                  "パス")
MYE_STR(AiChg_FilterKind,     "Kind",                                  "種類")
MYE_STR(AiChg_FilterAttribution, "Attribution",                        "帰属")
MYE_STR(AiChg_FilterAny,      "(any)",                                 "(すべて)")
MYE_STR(AiChg_KindAdded,      "Added",                                 "追加")
MYE_STR(AiChg_KindModified,   "Modified",                              "変更")
MYE_STR(AiChg_KindDeleted,    "Deleted",                               "削除")
MYE_STR(AiChg_KindRenamed,    "Renamed",                               "リネーム")
MYE_STR(AiChg_AttrVerified,   "Verified",                              "検証済み")
MYE_STR(AiChg_AttrClaimed,    "Claimed",                               "申告あり")
MYE_STR(AiChg_AttrInferred,   "Inferred",                              "推定")
MYE_STR(AiChg_AttrUnknown,    "Unknown",                               "不明")
MYE_STR(AiChg_AttrVerifiedNote, "The edit the AI tool declared produces exactly the content that was written.",
                              "AI の道具が宣言した編集の結果が、書かれた内容と一致している。")
MYE_STR(AiChg_AttrClaimedNote, "The AI (or its tool) reported this change and nothing observed contradicts it.",
                              "AI (またはその道具) が申告した変更で、観測と矛盾しない。")
MYE_STR(AiChg_AttrInferredNote, "Nobody reported it; only the timing matches an active AI session.",
                              "誰も申告していない。時刻が稼働中の AI セッションに近いだけ。")
MYE_STR(AiChg_AttrUnknownNote, "Nothing ties this change to an AI session or to the editor.",
                              "この変更を AI のセッションにもエディタにも結び付ける根拠が無い。")
MYE_STR(AiChg_AttrEditorNote, "The editor reported saving exactly this content, so this is your own save, not an AI's change.",
                              "エディタがこの内容を保存したと知らせ、観測した内容と一致した。AI の変更ではなく、利用者自身の保存。")
MYE_STR(AiChg_AttrRestoreNote, "The editor announced a restore that writes exactly this content.",
                              "エディタが予告した復元の結果と、観測した内容が一致した。")
MYE_STR(AiChg_ActorAi,        "AI",                                    "AI")
MYE_STR(AiChg_ActorEditor,    "Editor user",                           "エディタの操作")
MYE_STR(AiChg_ActorRestore,   "Restore",                               "復元")
MYE_STR(AiChg_ActorUnknown,   "Unknown",                               "不明")
MYE_STR(AiChg_CompleteLabel,  "Complete",                              "完全")
MYE_STR(AiChg_CoalescedLabel, "coalesced",                             "まとまった変更")
MYE_STR(AiChg_GapLabel,       "gap",                                   "取りこぼし")
MYE_STR(AiChg_NoBeforeLabel,  "no before",                             "変更前なし")
MYE_STR(AiChg_CoalescedNote,  "Several writes may have happened between the two states shown; the states in between were not recorded.",
                              "表示している 2 つの状態の間に複数回書かれた可能性がある。途中の状態は記録されていない。")
MYE_STR(AiChg_GapNote,        "Recorded after a period that was not watched (the service was stopped or the watcher overflowed): it shows only the difference across the gap.",
                              "監視していなかった間 (サービスの停止・監視のあふれ) の変更を後から拾った。間の経過は分からず、前後の差だけを示す。")
MYE_STR(AiChg_GapVerifyNote,  "Missed by the watcher and picked up later by the verification scan, so the time it was written is not known.",
                              "監視が取りこぼし、あとから検証の走査で拾った変更。書かれた時刻は分からない。")
MYE_STR(AiChg_NoBeforeNote,   "The content before the change was never seen, so there may be nothing to compare with and it cannot be restored.",
                              "変更前の内容を見ていないため、比較の相手が無いことがあり、元へ戻せない。")
MYE_STR(AiChg_Superseded,     "superseded",                            "置き換え済み")
MYE_STR(AiChg_SupersededNote, "A newer change took over this path (it was deleted and recreated, or renamed away).",
                              "このパスは、より新しい変更に引き継がれている (削除後の再作成、またはリネームで離れた)。")
MYE_STR(AiChg_Detail,         "Details",                               "詳細")
MYE_STR(AiChg_SelectRevision, "Select a change to see its details.",   "変更を選ぶと詳細が出ます。")
MYE_STR(AiChg_Attribution,    "Attribution",                           "帰属")
MYE_STR(AiChg_Evidence,       "Evidence",                              "根拠")
MYE_STR(AiChg_NoEvidence,     "(none)",                                "(なし)")
MYE_STR(AiChg_Candidates,     "Candidate sessions",                    "候補のセッション")
MYE_STR(AiChg_EvObserved,     "The file watcher saw this change.",     "ファイル監視がこの変更を見た。")
MYE_STR(AiChg_EvOpWindow,     "It happened while an AI tool operation was running on this path.",
                              "AI の道具がこのパスを操作している間に起きた。")
MYE_STR(AiChg_EvBeforeMatch,  "The content before the change equals what the tool read when its operation began.",
                              "変更前の内容が、道具が操作の開始時に読んだ内容と一致した。")
MYE_STR(AiChg_EvDeclaredEditMatch, "Applying the edit the tool declared gives exactly the content that was written.",
                              "道具が宣言した編集を当てた結果が、書かれた内容と一致した。")
MYE_STR(AiChg_EvReportHashMatch, "The AI's change report names the same before and after content.",
                              "AI の変更報告の Before / After が、観測した内容と一致した。")
MYE_STR(AiChg_EvReportOnly,   "The AI reported this change, but it could not be matched to what was observed.",
                              "AI が変更を報告したが、観測と照合できなかった。")
MYE_STR(AiChg_EvWorktree,     "It happened inside the dedicated working tree of the session.",
                              "そのセッション専用の作業ツリーの中で起きた。")
MYE_STR(AiChg_EvTimeNear,     "It happened close in time to an active AI session (timing only).",
                              "稼働中の AI セッションの活動に時刻が近かった (時刻だけの推定)。")
MYE_STR(AiChg_EvEditorSaved,  "The editor reported saving this content.", "エディタがこの内容を保存したと知らせた。")
MYE_STR(AiChg_EvRestoreExpected, "The editor announced a restore that writes this content.",
                              "エディタが、この内容を書く復元を予告していた。")
MYE_STR(AiChg_EvOverlap,      "Operations of different sessions overlapped on this path, so one session cannot be named.",
                              "別のセッションの操作がこのパスで重なっていて、1 つのセッションに絞れない。")
MYE_STR(AiChg_EvPreexisting,  "The change was already in the working tree before the session started, or happened while nothing was watching.",
                              "セッションの開始より前から作業ツリーにあった変更、または監視していない間の変更。")
MYE_STR(AiChg_EvOther,        "Other evidence",                        "その他の根拠")
MYE_STR(AiChg_SrcStartupGap,  "Found by the rescan when the service started (it had been stopped).",
                              "サービスが止まっていた間の変更を、起動時の再走査で見つけた。")
MYE_STR(AiChg_SrcOverflowGap, "Found by a rescan after the watcher overflowed.",
                              "監視があふれたあと、再走査で見つけた。")
MYE_STR(AiChg_SrcVerifyGap,   "Missed by the watcher and picked up later by the verification scan.",
                              "監視が取りこぼし、あとから検証の走査で拾った。")
MYE_STR(AiChg_ModeLines,      "line diff",                             "行の差分")
MYE_STR(AiChg_ModeWhole,      "whole file",                            "ファイル全体")
MYE_STR(AiChg_ModeBinary,     "binary",                                "バイナリ")
MYE_STR(AiChg_ModeExcluded,   "excluded",                              "除外")
MYE_STR(AiChg_ModeUnavailable, "unavailable",                          "取得不可")
MYE_STR(AiChg_ModeWholeNote,  "The file was too big to diff line by line, so the whole file is shown as one change.",
                              "大きいため行ごとの差分にできず、ファイル全体を 1 つの変更として示している。")
MYE_STR(AiChg_ModeBinaryNote, "Binary file: there is no line diff.",   "バイナリのファイルなので、行の差分はありません。")
MYE_STR(AiChg_ModeExcludedNote, "The file matches a secret-file pattern, so its content was not stored and no diff is shown.",
                              "秘密情報のパターンに当たるファイルなので、内容を保存しておらず、差分も出せません。")
MYE_STR(AiChg_ModeUnavailableNote, "The content could not be read, so no diff is available.",
                              "内容を読めなかったため、差分がありません。")
MYE_STR(AiChg_BlobMissing,    "The content cannot be shown (its stored copy is missing).",
                              "内容を表示できません (保存した複製が欠けています)。")
MYE_STR(AiChg_HunksLoading,   "Loading the diff...",                   "差分を読み込んでいます...")
MYE_STR(AiChg_HunksFailed,    "Could not load the whole diff.",        "差分を最後まで読み込めませんでした。")
MYE_STR(AiChg_NoHunks,        "No line changes in this revision.",     "この変更には行の差分がありません。")
MYE_STR(AiChg_LayoutInline,   "Inline",                                "インライン")
MYE_STR(AiChg_LayoutSplit,    "Side by side",                          "左右に並べる")
MYE_STR(AiChg_OpenFile,       "Open file",                             "ファイルを開く")
MYE_STR(AiChg_ShowInExplorer, "Show in Explorer",                      "エクスプローラーで場所を開く")
MYE_STR(AiChg_Size,           "Size",                                  "大きさ")
MYE_STR(AiChg_Observed,       "Observed",                              "観測した時刻")
MYE_STR(AiChg_Review,         "Review",                                "レビュー")
MYE_STR(AiChg_ColPath,        "Path",                                  "パス")
MYE_STR(AiChg_ColKind,        "Kind",                                  "種類")
MYE_STR(AiChg_ColWho,         "Attribution",                           "帰属")
MYE_STR(AiChg_ColTime,        "Time",                                  "時刻")

// ---- シーンの変更の強調・一覧 (M104m) ----
MYE_STR(AiChg_SceneBand,      "Open scene",                            "開いているシーン")
MYE_STR(AiChg_OverlayShow,    "Highlight changes in the Hierarchy",    "Hierarchy で変更を強調する")
MYE_STR(AiChg_OverlayAdded,   "added",                                 "追加")
MYE_STR(AiChg_OverlayModified, "modified",                             "変更")
MYE_STR(AiChg_OverlayRemoved, "removed",                               "削除")
MYE_STR(AiChg_OverlayAck,     "Mark as seen up to here",               "ここまで確認済みにする")
MYE_STR(AiChg_OverlayAckNote, "A display-only mark kept in your editor settings. Nothing is written to the record or the service, and it is not a review.",
                              "エディタの設定に残る、表示だけの印です。記録にもサービスにも何も書き込まず、レビューではありません。")
MYE_STR(AiChg_OverlayShowAll, "Show everything again",                 "全部もう一度表示")
MYE_STR(AiChg_OverlayIncomplete, "Some changes could not be parsed, so this summary may be incomplete.",
                              "一部の変更は解析できなかったため、この集計は不完全かもしれません。")
MYE_STR(AiChg_OverlayTruncated, "There are too many changes; only part of them are counted.",
                              "変更が多すぎるため、一部だけを集計しています。")
MYE_STR(AiChg_OverlayNoScene, "No scene, prefab or actor file is open.", "シーン・プレハブ・アクターのファイルを開いていません。")
MYE_STR(AiChg_OverlayLoading, "Loading...",                            "読み込み中...")
MYE_STR(AiChg_SceneChanges,   "Scene changes",                         "シーンの変更")
MYE_STR(AiChg_SceneChangesLoading, "Loading the scene changes...",     "シーンの変更を読み込んでいます...")
MYE_STR(AiChg_SceneChangesFailed, "Could not load all the scene changes.", "シーンの変更を最後まで読み込めませんでした。")
MYE_STR(AiChg_NoSceneChanges, "No structural changes in this revision.", "この変更には構造の変更がありません。")
MYE_STR(AiChg_SceneClickHint, "Click a row to select that entity in the open scene.",
                              "行をクリックすると、開いているシーンのそのエンティティを選択します。")
MYE_STR(AiChg_SceneNotOpen,   "This scene is not the one that is open, so nothing was selected.",
                              "このシーンは開いているシーンではないため、選択しませんでした。")
MYE_STR(AiChg_EntityGone,     "This entity does not exist in the open scene (deleted, or not saved yet), so it cannot be selected.",
                              "このエンティティは開いているシーンに存在しない (削除された、または未保存) ため、選択できません。")
MYE_STR(AiChg_ScKindEntityAdded, "Entity added",                       "エンティティを追加")
MYE_STR(AiChg_ScKindEntityRemoved, "Entity removed",                   "エンティティを削除")
MYE_STR(AiChg_ScKindHierarchy, "Parent / order changed",               "親・並びの変更")
MYE_STR(AiChg_ScKindComponentAdded, "Component added",                 "コンポーネントを追加")
MYE_STR(AiChg_ScKindComponentRemoved, "Component removed",             "コンポーネントを削除")
MYE_STR(AiChg_ScKindField,    "Field changed",                         "フィールドの変更")
MYE_STR(AiChg_ScKindEntityModified, "Entity property changed",         "エンティティの属性の変更")
MYE_STR(AiChg_ScKindPrefabAsset, "Prefab asset changed (the prefab file itself)",
                              "プレハブ本体 (ファイル自体) の変更")
MYE_STR(AiChg_ScKindPrefabInstance, "Prefab instance source changed (which prefab it points to)",
                              "プレハブのインスタンスの参照元の変更")
MYE_STR(AiChg_ScKindPrefabOverride, "Prefab override changed (an edit that applies to this instance only)",
                              "プレハブの上書き (このインスタンスだけの編集) の変更")
MYE_STR(AiChg_ScKindPrefabPropagation, "Propagated from a prefab change", "プレハブの変更の波及")
MYE_STR(AiChg_ScKindUnparsed, "Could not compare structurally",        "構造を比べられなかった")
MYE_STR(AiChg_ScGoCause,      "Go to the cause",                       "原因の変更へ移動")
MYE_STR(AiChg_ScPropLimits,   "Not every scene was covered: {unreadable} unreadable, {skipped} skipped by the limit, {omitted} rows omitted, {legacy} old-format instances",
                              "波及を調べきれなかった範囲: 読めないシーン {unreadable}、上限で読まなかったシーン {skipped}、省いた行 {omitted}、旧形式のインスタンス {legacy}")
MYE_STR(AiChg_ScWholeScene,   "(whole document)",                      "(文書全体)")
MYE_STR(AiChg_BadgeAdded,     "Added in the file",                     "ファイルに追加された")
MYE_STR(AiChg_BadgeModified,  "Modified in the file",                  "ファイルで変更された")
MYE_STR(AiChg_BadgeDescendant, "A descendant has changes",             "子孫に変更があります")
MYE_STR(AiChg_BadgeMore,      "(and more)",                            "(ほか)")
MYE_STR(AiChg_BadgePropagated, "Carried over from a prefab change (not edited in this file)", "プレハブの変更が伝わった (このファイルでは編集されていない)")

// ---- Inspector の印・ワイヤ箱・色の設定 (M104m2) ----
MYE_STR(AiChg_InspBefore,     "Before:",                               "変更前:")
MYE_STR(AiChg_InspAfter,      "After:",                                "変更後:")
MYE_STR(AiChg_InspNone,       "(none)",                                "(なし)")
MYE_STR(AiChg_InspOverride,   "Prefab override changed in the file (applies to this instance only)",
                              "ファイルでプレハブの上書きが変更された (このインスタンスだけの編集)")
MYE_STR(AiChg_InspPropagated, "Carried over from a prefab change. Cause:", "プレハブの変更が伝わった。原因:")
MYE_STR(AiChg_InspComponentAdded, "Component added in the file",       "コンポーネントがファイルに追加された")
MYE_STR(AiChg_InspChangedFields, "Changed fields (before):",           "変更されたフィールド (変更前):")
MYE_STR(AiChg_OverlayConflict, "conflict",                             "競合")
MYE_STR(AiChg_ColorSettings,  "Highlight colors",                      "強調の色")
MYE_STR(AiChg_ColorReset,     "Reset to default",                      "既定に戻す")
MYE_STR(AiChg_ColorNote,      "Used by the Hierarchy badges, the Inspector marks and the Scene view boxes. Saved in your editor settings.",
                              "Hierarchy のバッジ・Inspector の印・Scene View の枠に使います。エディタの設定に保存されます。")
MYE_STR(AiChg_BoxesOmitted,   "Scene view box limit reached. Not outlined:", "Scene View の枠の上限に達しました。枠を出していない数:")

// ---- レビュー (M104o) ----
MYE_STR(AiChg_RvPending,      "Pending",                               "未確認")
MYE_STR(AiChg_RvApproved,     "Approved",                              "承認済み")
MYE_STR(AiChg_RvRejected,     "Rejected",                              "却下")
MYE_STR(AiChg_RvNeedsReview,  "Needs review",                          "要確認")
MYE_STR(AiChg_RvPartiallyApproved, "Partially approved",               "一部承認")
MYE_STR(AiChg_RvPartiallyRejected, "Partially rejected",               "一部却下")
MYE_STR(AiChg_RvActApprove,   "Approve",                               "承認")
MYE_STR(AiChg_RvActReject,    "Reject",                                "却下")
MYE_STR(AiChg_RvActNeedsReview, "Needs review",                        "要確認")
MYE_STR(AiChg_RvActReopen,    "Reopen",                                "再開")
MYE_STR(AiChg_RvNoteHint,     "Note (optional)",                       "メモ (任意)")
MYE_STR(AiChg_RvExplainApprove, "Approving only records that you checked this. It does not stage, commit or push anything and writes no file.",
                              "承認は「確認した」という記録だけです。git の stage・commit・push も、ファイルの書き込みもしません。")
MYE_STR(AiChg_RvExplainReject, "Rejecting does not remove the change. Restoring is a separate operation.",
                              "却下しても変更は消えません。元に戻すのは「復元」で、別の操作です。")
MYE_STR(AiChg_RvNotReviewable, "This change was made by you (an editor save or a restore), so it is not reviewed.",
                              "この変更は利用者自身の操作 (エディタの保存・復元) なので、レビューの対象ではありません。")
MYE_STR(AiChg_RvHistory,      "Review history",                        "レビューの履歴")
MYE_STR(AiChg_RvNoHistory,    "(no review records yet)",               "(レビューの記録はまだありません)")
MYE_STR(AiChg_RvScopeRevision, "Whole change",                         "変更全体")
MYE_STR(AiChg_RvScopeHunk,    "Hunk",                                  "Hunk")
MYE_STR(AiChg_RvScopeEntity,  "Entity",                                "エンティティ")
MYE_STR(AiChg_RvScopeComponent, "Component",                           "コンポーネント")
MYE_STR(AiChg_RvScopeField,   "Field",                                 "フィールド")
MYE_STR(AiChg_RvSending,      "Recording the review...",               "レビューを記録しています...")
MYE_STR(AiChg_RvFailed,       "Could not record the review:",          "レビューを記録できませんでした:")
MYE_STR(AiChg_RvPartialDone,  "{recorded} of {total} targets were recorded before it failed.",
                              "失敗するまでに {total} 件中 {recorded} 件を記録しました。")
MYE_STR(AiChg_RvErrNotFound,  "The target is no longer there (the list may be out of date). Nothing was recorded.",
                              "対象が見つかりません (一覧が古いかもしれません)。何も記録していません。")
MYE_STR(AiChg_RvErrTimeout,   "The service did not answer in time. The review may or may not be recorded; the list is being refreshed.",
                              "サービスが時間内に応答しませんでした。記録されたかどうか分かりません。一覧を取り直しています。")
MYE_STR(AiChg_RvErrDisconnected, "The connection to the service is down. Nothing was recorded.",
                              "サービスとの接続が切れています。何も記録していません。")
MYE_STR(AiChg_RvErrBadArgs,   "The service refused the request:",      "サービスが要求を受け付けませんでした:")
MYE_STR(AiChg_RvPanel,        "Review",                                "レビュー")
MYE_STR(AiChg_RvLeafCounts,   "Items",                                 "内訳")
MYE_STR(AiChg_RvHunkSelected, "Selected hunk",                         "選んだ Hunk")
MYE_STR(AiChg_RvHunkNone,     "Click a hunk header in the diff to review that hunk on its own.",
                              "差分の Hunk の見出しをクリックすると、その Hunk だけをレビューできます。")
MYE_STR(AiChg_RvSceneSelected, "Selected scene change",                "選んだシーンの変更")
MYE_STR(AiChg_RvSceneNone,    "Click a scene change row to review it on its own.",
                              "シーンの変更の行をクリックすると、その変更だけをレビューできます。")
MYE_STR(AiChg_RvSceneScope,   "Scope",                                 "範囲")
MYE_STR(AiChg_RvFilter,       "Review",                                "レビュー")
MYE_STR(AiChg_RvBulkSelected, "Review selected changes",               "選んだ変更をまとめてレビュー")
MYE_STR(AiChg_RvBulkSession,  "Review all changes of this session",    "このセッションの変更をまとめてレビュー")
MYE_STR(AiChg_RvMultiHint,    "Ctrl+click or Shift+click to select several changes.",
                              "Ctrl+クリック / Shift+クリックで複数の変更を選べます。")
MYE_STR(AiChg_RvSelectedCount, "selected",                             "件を選択中")
MYE_STR(AiChg_RvConfirmTitle, "Record this review for many changes?###AiChgRvConfirm",
                              "まとめてレビューを記録しますか?###AiChgRvConfirm")
MYE_STR(AiChg_RvConfirmBody,  "This records \"{action}\" for {count} changes.",
                              "{count} 件の変更に「{action}」を記録します。")
MYE_STR(AiChg_RvConfirmSkipped, "{skipped} changes made by you (editor saves, restores) are left out.",
                              "利用者自身の操作 (エディタの保存・復元) の変更 {skipped} 件は対象に含めません。")
MYE_STR(AiChg_RvConfirmOk,    "Record",                                "記録する")
MYE_STR(AiChg_RvCollecting,   "Collecting the changes of this session...", "セッションの変更を集めています...")
MYE_STR(AiChg_RvCollectFailed, "Could not collect every change of this session, so nothing will be recorded.",
                              "セッションの変更を集めきれなかったため、何も記録しません。")
MYE_STR(AiChg_RvNothingToReview, "There is nothing to review here.",   "レビューの対象がありません。")
MYE_STR(AiChg_RvTruncated,    "(counted partly)",                      "(一部だけ集計)")
MYE_STR(AiChg_RsButtonFile, "Restore...", "復元...")
MYE_STR(AiChg_RsButtonHunk, "Restore selected hunk...", "選んだ Hunk を復元...")
MYE_STR(AiChg_RsNotRestorableActor, "Your own edits (editor saves, restores) are not restored here. Use Undo or git.",
                              "利用者自身の編集 (エディタの保存・復元) はここでは戻しません。Undo か git を使ってください。")
MYE_STR(AiChg_RsNeedHunk, "Click a hunk header in the diff to restore that hunk on its own.", "差分の Hunk の見出しをクリックすると、その Hunk だけを復元できます。")
MYE_STR(AiChg_RsTitle, "Restore preview###AiChgRestore", "復元のプレビュー###AiChgRestore")
MYE_STR(AiChg_RsTarget, "Target", "対象")
MYE_STR(AiChg_RsScopeFile, "the whole file (back to the content from before this change)", "ファイル全体 (この変更の前の内容へ)")
MYE_STR(AiChg_RsScopeHunks, "the selected hunk(s) only", "選んだ Hunk だけ")
MYE_STR(AiChg_RsPreparing, "Preparing... (reading the current file)", "準備中です (今のファイルを読んでいます)...")
MYE_STR(AiChg_RsFailed, "Could not prepare the preview:", "プレビューを準備できませんでした:")
MYE_STR(AiChg_RsBlocks, "Cannot restore right now:", "今は復元できません:")
MYE_STR(AiChg_RsNoBlocks, "Nothing blocks the restore right now.", "今、復元を止める理由はありません。")
MYE_STR(AiChg_RsResult, "Check against the current content", "今の内容との照合")
MYE_STR(AiChg_RsWillWrite, "What the restore would do", "戻すと行う操作")
MYE_STR(AiChg_RsNotes, "Notes", "注記")
MYE_STR(AiChg_RsNoWrite, "Restoring is possible only when the content matches and nothing blocks it. Closing this preview changes nothing.", "内容が一致していて止める理由が無いときだけ復元できます。このプレビューを閉じても何も変わりません。")
MYE_STR(AiChg_RsDiffChange, "How the content changes when restored", "戻すと変わる内容")
MYE_STR(AiChg_RsDiffConflict, "Where it stopped matching (current content -> the recorded After)", "合わなくなった位置 (今の内容 -> 記録した After)")
MYE_STR(AiChg_RsHashLine, "Content hashes: current {now} / before the change {before} / after the change {after}",
                              "内容のハッシュ: 今 {now} / 変更前 {before} / 変更後 {after}")
MYE_STR(AiChg_RsNone, "none", "なし")
MYE_STR(AiChg_RsSuperseded, "This change was replaced by a later change of the same path; the current content decides below.",
                              "この変更は、同じパスの後の変更に置き換わっています。下の照合は今の内容で決まります。")
MYE_STR(AiChg_RsVerdictReady, "The current content matches what was recorded. This can be restored.", "今の内容が記録と一致しています。復元できます。")
MYE_STR(AiChg_RsVerdictRestored, "Already restored. Nothing would be written.", "既に戻っています。何も書きません。")
MYE_STR(AiChg_RsVerdictConflict, "Conflict: the current content differs from what was recorded, so nothing is restored automatically.",
                              "競合しています。今の内容が記録と違うため、自動では戻しません。")
MYE_STR(AiChg_RsVerdictNotRestorable, "This cannot be restored.", "これは復元できません。")
MYE_STR(AiChg_RsIssuePath, "The destination path was rejected:", "書き先のパスを拒否しました:")
MYE_STR(AiChg_RsIssueActor, "Only changes made by an AI or by an unknown actor can be restored.", "復元できるのは、AI か不明な行為者の変更だけです。")
MYE_STR(AiChg_RsIssueNoBefore, "The content from before this change was never seen, so there is nothing to restore to.",
                              "この変更の前の内容を見ていないため、戻す先がありません。")
MYE_STR(AiChg_RsIssueBeforeGone, "The stored copy of the content from before this change is missing, excluded or expired.",
                              "この変更の前の内容の保存コピーが、欠けている・除外されている・期限切れです。")
MYE_STR(AiChg_RsIssueAfterUnknown, "The content after this change is not stored (excluded), so it cannot be compared with the current file.",
                              "この変更の後の内容を保存していない (除外) ため、今のファイルと比べられません。")
MYE_STR(AiChg_RsIssueHunkModified, "Only a modified file can be restored hunk by hunk. Restore the whole file instead.",
                              "Hunk 単位で戻せるのは内容の変更だけです。ファイル全体を復元してください。")
MYE_STR(AiChg_RsIssueHunkLines, "This file has no line hunks (too large, binary or excluded). Restore the whole file instead.",
                              "このファイルには行の Hunk がありません (大きすぎる・バイナリ・除外)。ファイル全体を復元してください。")
MYE_STR(AiChg_RsIssueHunkOversize, "The selected hunk is too large to be kept. Restore the whole file instead.",
                              "選んだ Hunk は大きすぎて保存していません。ファイル全体を復元してください。")
MYE_STR(AiChg_RsIssueHunkNone, "No hunk is selected.", "Hunk が選ばれていません。")
MYE_STR(AiChg_RsIssueUnreadable, "The current file could not be read.", "今のファイルを読めませんでした。")
MYE_STR(AiChg_RsIssueTooLarge, "The current file is larger than the 8 MiB the check can read, so it is not judged.",
                              "今のファイルが、照合で読める 8 MiB を超えるため、判定しません。")
MYE_STR(AiChg_RsIssueNotAFile, "The path is a folder or a link now, not a file.", "今のパスはファイルではなく、フォルダかリンクです。")
MYE_STR(AiChg_RsIssueChanged, "The file was edited after this change (its content is neither the recorded After nor the Before).",
                              "この変更のあとにファイルが編集されています (内容が、記録した After とも Before とも違います)。")
MYE_STR(AiChg_RsIssueOccupied, "This change deleted the file, but something exists at that path now.", "この変更はファイルを削除しましたが、今そのパスに何かがあります。")
MYE_STR(AiChg_RsIssueOldOccupied, "This change renamed the file, but something exists under the old name now.", "この変更は名前を変更しましたが、今の古い名前に何かがあります。")
MYE_STR(AiChg_RsIssueHunkAmbiguous, "A hunk matches in more than one place, so it cannot be told which one to restore.",
                              "Hunk が 2 か所以上に一致するため、どれを戻すか決められません。")
MYE_STR(AiChg_RsIssueHunkNotFound, "A hunk's text is no longer in the file (it was edited after this change).",
                              "Hunk の内容がファイルにありません (この変更のあとに編集されています)。")
MYE_STR(AiChg_RsIssueHunkOverlap, "The selected hunks overlap in the current file.", "選んだ Hunk が、今のファイルで重なっています。")
MYE_STR(AiChg_RsPathEmpty, "the path is empty", "パスが空です")
MYE_STR(AiChg_RsPathAbsolute, "an absolute path, drive or network path", "絶対パス・ドライブ名・ネットワークパスです")
MYE_STR(AiChg_RsPathTraversal, "it contains . or .. (it could leave the project)", "「.」か「..」を含みます (プロジェクトの外へ出られます)")
MYE_STR(AiChg_RsPathSeparator, "a backslash or an empty path part", "バックスラッシュか空の要素を含みます")
MYE_STR(AiChg_RsPathInvalidChar, "a character that is not allowed in a file name", "ファイル名に使えない文字を含みます")
MYE_STR(AiChg_RsPathStream, "a colon (alternate data stream)", "コロンを含みます (代替データストリーム)")
MYE_STR(AiChg_RsPathReserved, "a reserved Windows device name (CON, NUL, COM1 ...)", "Windows の予約デバイス名です (CON・NUL・COM1 など)")
MYE_STR(AiChg_RsPathTrailing, "a name ending with a space or a period", "名前の末尾が空白かピリオドです")
MYE_STR(AiChg_RsPathProtected, "inside .git or .mye (never written)", ".git / .mye の中です (書き込みません)")
MYE_STR(AiChg_RsPathOutside, "it is not inside the project folder", "プロジェクトのフォルダの外です")
MYE_STR(AiChg_RsPathLink, "the path or a parent folder is a symbolic link or junction", "パスか親フォルダがシンボリックリンク・ジャンクションです")
MYE_STR(AiChg_RsPathParentFile, "a parent of the path is a file", "親が、フォルダではなくファイルです")
MYE_STR(AiChg_RsBlockTrack, "the change tracking service is not connected (the content from before the change cannot be fetched)",
                              "追跡サービスに接続できていません (変更前の内容を取れません)")
MYE_STR(AiChg_RsBlockJournal, "another restore is in progress or needs recovery", "別の復元が進行中か、回復待ちです")
MYE_STR(AiChg_RsBlockBlob, "the stored copy of the content from before the change is missing", "変更前の内容の保存コピーが欠けています")
MYE_STR(AiChg_RsOpOverwrite, "Overwrite {path} with the content from before this change ({size})", "{path} を、この変更の前の内容 ({size}) で書き換える")
MYE_STR(AiChg_RsOpOverwriteHunks, "Rewrite {path} with the selected hunk(s) reverted ({size} afterwards)",
                              "{path} を、選んだ Hunk を戻した内容 (戻した後 {size}) で書き換える")
MYE_STR(AiChg_RsOpDelete, "DELETE {path} (this change added the file)", "{path} を削除する (この変更が追加したファイル)")
MYE_STR(AiChg_RsOpCreate, "Create {path} with the content from before this change ({size})", "{path} を、この変更の前の内容 ({size}) で作る")
MYE_STR(AiChg_RsOpRename, "Rename {from} back to {to}", "{from} の名前を {to} へ戻す")
MYE_STR(AiChg_RsHunkMatch, "Hunk #{id}: found at the recorded position.", "Hunk #{id}: 記録した位置で見つかりました。")
MYE_STR(AiChg_RsHunkShiftedDown, "Hunk #{id}: found {lines} line(s) below the recorded position (the file changed above it).",
                              "Hunk #{id}: 記録した位置より {lines} 行下で見つかりました (上でファイルが変わっています)。")
MYE_STR(AiChg_RsHunkShiftedUp, "Hunk #{id}: found {lines} line(s) above the recorded position (the file changed above it).",
                              "Hunk #{id}: 記録した位置より {lines} 行上で見つかりました (上でファイルが変わっています)。")
MYE_STR(AiChg_RsHunkRestored, "Hunk #{id}: already restored.", "Hunk #{id}: 既に戻っています。")
MYE_STR(AiChg_RsHunkAmbiguous, "Hunk #{id}: the same text appears in more than one place.", "Hunk #{id}: 同じ内容が 2 か所以上にあります。")
MYE_STR(AiChg_RsHunkNotFound, "Hunk #{id}: the text is no longer in the file.", "Hunk #{id}: ファイルに内容が見つかりません。")
MYE_STR(AiChg_RsNoteDelete, "This deletes a file.", "ファイルを削除します。")
MYE_STR(AiChg_RsNoteReferences, "Whether any code or asset still refers to the file has not been checked.", "このファイルを参照しているコードやアセットがあるかは確かめていません。")
MYE_STR(AiChg_RsNoteShifted, "Some hunks were found at a different line than recorded.", "記録した行と違う位置で見つかった Hunk があります。")
MYE_STR(AiChg_RsNoteStaged, "{path} is staged in git. Only the working tree changes; the index stays as it is.",
                              "{path} は git で stage 済みです。変わるのは作業ツリーだけで、Index の内容は変わりません。")
MYE_STR(AiChg_RsNoteStagedUnknown, "Whether these files are staged in git is unknown (source control is not available). The index is never touched.",
                              "これらのファイルが git で stage 済みかは分かりません (ソース管理が使えません)。Index には触りません。")
MYE_STR(AiChg_RsNoteMeta, "A .meta file is involved: whether its guid changes has not been checked.", ".meta が含まれます。guid が変わるかは確かめていません。")
MYE_STR(AiChg_RsNoteStageB, "After restoring, open documents will be reloaded or scripts recompiled.", "戻したあと、開いている文書の読み直しかスクリプトの再コンパイルが要ります。")
MYE_STR(AiChg_RsNoteStageC, "After restoring, the editor will need a restart (a schema or .meta changed).",
                              "戻したあと、エディタの再起動が要ります (スキーマか .meta が変わります)。")
MYE_STR(AiChg_RvBulkOperation, "Review all changes of this operation", "この操作の変更をまとめてレビュー")
MYE_STR(AiChg_RvFileAggregate, "This file (all its changes)", "このファイル (全ての変更)")
MYE_STR(AiChg_RvOperationAggregate, "This operation", "この操作")
MYE_STR(AiChg_RvNoOperation, "This change does not belong to an operation.", "この変更は操作に属していません。")
MYE_STR(AiChg_HeadBefore, "Before (first part)", "変更前 (先頭)")
MYE_STR(AiChg_HeadAfter, "After (first part)", "変更後 (先頭)")
MYE_STR(AiChg_HeadLoading, "Loading the first part...", "先頭を読み込んでいます...")
MYE_STR(AiChg_HeadFailed, "Could not load the content.", "内容を読み込めませんでした。")
MYE_STR(AiChg_HeadBinary, "(binary content, {bytes})", "(バイナリ、{bytes})")
MYE_STR(AiChg_HeadTruncated, "... only the first {bytes} of {total} are shown.", "... {total} のうち先頭の {bytes} だけを表示しています。")
MYE_STR(AiChg_HeadWhole, "This file is too large for a line diff, so only the start of each side is shown.", "このファイルは行の差分には大きすぎるため、両側の先頭だけを表示します。")
MYE_STR(AiChg_RsApply, "Restore", "復元する")
MYE_STR(AiChg_RsWillApply, "Writes the files listed above. A copy of each current file is kept first, so everything can be put back if a step fails.", "上に挙げたファイルを書き込みます。先に今のファイルの複写を残すので、途中で失敗しても元へ戻せます。")
MYE_STR(AiChg_RrTitle, "Restoring###AiChgRestoreRun", "復元中###AiChgRestoreRun")
MYE_STR(AiChg_RrResultTitle, "Restore result###AiChgRestoreResult", "復元の結果###AiChgRestoreResult")
MYE_STR(AiChg_RrPhaseRecheck, "Checking again that nothing changed since the preview...", "プレビューのあとで何も変わっていないか、もう一度確かめています...")
MYE_STR(AiChg_RrPhaseFetch, "Fetching the content from before the change ({step}/{total})", "変更前の内容を取得しています ({step}/{total})")
MYE_STR(AiChg_RrPhaseSave, "Saving a copy of the current files to the recovery journal ({step}/{total})", "今のファイルの複写を復元ジャーナルへ保存しています ({step}/{total})")
MYE_STR(AiChg_RrPhaseApply, "Writing files ({step}/{total})", "ファイルを書き込んでいます ({step}/{total})")
MYE_STR(AiChg_RrPhaseVerify, "Reading the written files back to check them ({step}/{total})", "書いたファイルを読み直して確かめています ({step}/{total})")
MYE_STR(AiChg_RrPhaseRollback, "A step failed. Putting the original content back ({step}/{total})", "途中で失敗しました。元の内容へ戻しています ({step}/{total})")
MYE_STR(AiChg_RrCancelHint, "You can cancel until the first file is written.", "最初のファイルを書くまでは取り消せます。")
MYE_STR(AiChg_RrNoCancel, "Files are being written. Do not close the editor now.", "ファイルを書き込み中です。エディタを閉じないでください。")
MYE_STR(AiChg_RrCancel, "Cancel the restore", "復元を取り消す")
MYE_STR(AiChg_RrDoneCommitted, "Restored: {ops} operation(s) were written and read back successfully.", "復元しました。{ops} 件の操作を書き込み、読み直して確かめました。")
MYE_STR(AiChg_RrDoneBlocked, "Nothing was written.", "何も書き込んでいません。")
MYE_STR(AiChg_RrDoneCancelled, "Cancelled. Nothing was written.", "取り消しました。何も書き込んでいません。")
MYE_STR(AiChg_RrDoneRolledBack, "A step failed, so everything that had been written was put back to the original content.", "途中で失敗したので、書いた内容を全部、元の内容へ戻しました。")
MYE_STR(AiChg_RrDoneRecovery, "Some files could not be put back safely and were left untouched. Use the recovery screen to decide what to do.", "安全に戻せなかったファイルがあり、触らずに残しました。回復の画面で、どうするか選んでください。")
MYE_STR(AiChg_RrWhyGate, "Something blocks the restore now:", "今、復元を止める理由があります:")
MYE_STR(AiChg_RrWhyPlan, "The files changed after the preview, so the plan is no longer the same.", "プレビューのあとでファイルが変わり、計画が同じではなくなりました。")
MYE_STR(AiChg_RrWhyPreview, "Could not check the files again ({detail}).", "もう一度の確認ができませんでした ({detail})。")
MYE_STR(AiChg_RrWhyFetch, "Could not fetch the content from before the change from the tracking service ({detail}).", "変更前の内容を追跡サービスから取得できませんでした ({detail})。")
MYE_STR(AiChg_RrWhyBlob, "The fetched content does not match its recorded hash ({detail}), so it was not written.", "取得した内容が記録したハッシュと合わないので ({detail})、書きませんでした。")
MYE_STR(AiChg_RrWhyJournal, "Could not write the recovery journal, so nothing was changed.", "復元ジャーナルを書けなかったので、何も変更していません。")
MYE_STR(AiChg_RrWhyContent, "{detail} changed after the preview.", "{detail} がプレビューのあとで変わりました。")
MYE_STR(AiChg_RrWhyPath, "The path {detail} is no longer safe to write.", "パス {detail} は、もう書き込んでよい場所ではありません。")
MYE_STR(AiChg_RrWhyWrite, "Writing {detail} failed.", "{detail} の書き込みに失敗しました。")
MYE_STR(AiChg_RrWhyVerify, "{detail} did not read back as expected.", "{detail} を読み直すと、期待した内容ではありませんでした。")
MYE_STR(AiChg_RrWhyException, "An unexpected error stopped the restore ({detail}).", "予期しない例外で復元を止めました ({detail})。")
MYE_STR(AiChg_RrWhyNotRecoverable, "There is nothing to recover for this journal.", "このジャーナルには、回復の対象がありません。")
MYE_STR(AiChg_RrUnresolved, "Left untouched:", "触らずに残したファイル:")
MYE_STR(AiChg_RrRecordPending, "The history entry could not be sent to the tracking service yet. It is sent again when the connection returns; until then the writes show up as changes by an unknown actor.", "履歴の記録を追跡サービスへまだ送れていません。つながり直したら送り直します。それまでは、この書き込みは「行為者が分からない変更」として現れます。")
MYE_STR(AiChg_RrJournalId, "Recovery journal: {id}", "復元ジャーナル: {id}")
MYE_STR(AiChg_RcTitle, "Restore recovery###AiChgRestoreRecovery", "復元の回復###AiChgRestoreRecovery")
MYE_STR(AiChg_RcIntro, "An earlier restore did not finish (the editor was closed during the write, or a rollback was incomplete). Nothing is changed until you choose below.", "前の復元が最後まで終わっていません (書き込み中にエディタが終了した、または巻き戻しが途中でした)。下で選ぶまで、何も変更しません。")
MYE_STR(AiChg_RcEntry, "Restore {id} ({state})", "復元 {id} ({state})")
MYE_STR(AiChg_RcColFile, "File", "ファイル")
MYE_STR(AiChg_RcColPre, "Before the restore", "復元の前")
MYE_STR(AiChg_RcColIntended, "What it was writing", "書こうとした内容")
MYE_STR(AiChg_RcColNow, "Now", "今")
MYE_STR(AiChg_RcAbsent, "(no file)", "(ファイルなし)")
MYE_STR(AiChg_RcNowPre, "same as before the restore", "復元の前と同じ")
MYE_STR(AiChg_RcNowIntended, "same as what the restore wrote", "復元が書いた内容と同じ")
MYE_STR(AiChg_RcNowOther, "differs from both (will not be touched)", "どちらとも違う (触りません)")
MYE_STR(AiChg_RcNowUnreadable, "cannot be read (will not be touched)", "読めません (触りません)")
MYE_STR(AiChg_RcBtnRestore, "Put back the content from before the restore", "復元の前の内容へ戻す")
MYE_STR(AiChg_RcBtnRestoreTip, "Only files whose content is what the restore wrote are put back; a file with any other content is never touched.", "復元が書いた内容のファイルだけを戻します。ほかの内容のファイルは触りません。")
MYE_STR(AiChg_RcBtnKeep, "Keep the current content", "今のままにする")
MYE_STR(AiChg_RcBroken, "The journal {id} cannot be read ({reason}). Its saved copies (the pre folder) are kept as they are.", "ジャーナル {id} を読めません ({reason})。保存した複写 (pre フォルダ) はそのまま残してあります。")
MYE_STR(AiChg_RcBtnIgnore, "Ignore this journal", "このジャーナルを無視する")
MYE_STR(AiChg_RcBlocked, "Cannot put back now:", "今は戻せません:")
MYE_STR(AiChg_RcNotice, "A restore needs recovery.", "回復が必要な復元があります。")
MYE_STR(AiChg_RcOpen, "Open the recovery screen...", "回復の画面を開く...")
MYE_STR(AiChg_RhTitle, "Restore history###AiChgRestoreHistory", "復元の履歴###AiChgRestoreHistory")
MYE_STR(AiChg_RhButton, "Restore history...", "復元の履歴...")
MYE_STR(AiChg_RhEmpty, "No restores have been recorded yet.", "記録された復元はまだありません。")
MYE_STR(AiChg_RhNeedService, "Connect to the tracking service to see the history.", "履歴を見るには、追跡サービスへの接続が要ります。")
MYE_STR(AiChg_RhColTime, "Started", "開始")
MYE_STR(AiChg_RhColState, "State", "状態")
MYE_STR(AiChg_RhColTarget, "Files", "ファイル")
MYE_STR(AiChg_RhStatePrepared, "Prepared", "準備済み")
MYE_STR(AiChg_RhStateApplying, "Writing", "書き込み中")
MYE_STR(AiChg_RhStateCommitted, "Restored", "復元済み")
MYE_STR(AiChg_RhStateRollingBack, "Rolling back", "巻き戻し中")
MYE_STR(AiChg_RhStateRolledBack, "Rolled back", "巻き戻した")
MYE_STR(AiChg_RhStateRecoveryRequired, "Needs recovery", "回復が必要")
MYE_STR(AiChg_RhStateRecovered, "Recovered", "回復済み")
MYE_STR(AiChg_SrButton, "Restore scene changes...", "シーンの変更を復元...")
MYE_STR(AiChg_SrTitle, "Restore scene changes###AiChgSceneRestore", "シーンの変更の復元###AiChgSceneRestore")
MYE_STR(AiChg_SrScopeField, "this field only", "このフィールドだけ")
MYE_STR(AiChg_SrScopeComponent, "this component (all its changes in this revision)", "このコンポーネント (この変更の中の全部)")
MYE_STR(AiChg_SrScopeEntity, "this entity (all its changes in this revision)", "このエンティティ (この変更の中の全部)")
MYE_STR(AiChg_SrScopeRevision, "every scene change of this revision", "この変更のシーンの変更の全部")
MYE_STR(AiChg_SrRows, "{n} scene change(s) in this scope", "この範囲のシーンの変更: {n} 件")
MYE_STR(AiChg_SrNotOpen, "This scene is not open in the editor. Open it to restore item by item, or restore it without opening it with the whole-file or hunk restore.", "このシーンはエディタで開いていません。開くと項目ごとに戻せます。開かずに戻すなら、ファイルまたは Hunk の復元を使います。")
MYE_STR(AiChg_SrNotOpenShort, "Open this scene to restore it item by item (or use the file / hunk restore).", "このシーンを開くと項目ごとに戻せます (開かずに戻すなら、ファイルまたは Hunk の復元)。")
MYE_STR(AiChg_SrBlockExternal, "an external change to the open scene is waiting: decide whether to load it first", "開いているシーンへの外部の変更の確認が保留中です。先に読み込むか決めてください")
MYE_STR(AiChg_SrBlockNoScene, "there is no scene to write to", "書き込む先のシーンがありません")
MYE_STR(AiChg_SrIssueActor, "Only changes made by an AI or by an unknown actor can be restored.", "復元できるのは、AI か不明な行為者の変更だけです。")
MYE_STR(AiChg_SrIssueNotOpen, "This is not a change of the scene that is open now.", "今開いているシーンの変更ではありません。")
MYE_STR(AiChg_SrIssueNoRows, "There is nothing in this scope.", "この範囲に項目がありません。")
MYE_STR(AiChg_SrIssueTooMany, "Too many items to restore at once. Choose a narrower scope.", "項目が多すぎて一度に戻せません。範囲を狭めてください。")
MYE_STR(AiChg_SrIssuePropagated, "This change was carried over from a prefab, so it cannot be restored here. Restore the prefab's own change instead (use \"Go to the cause\" in the list).", "この変更はプレハブから伝わったもので、ここでは戻せません。原因のプレハブの変更を戻してください (一覧の「原因の変更へ移動」)。")
MYE_STR(AiChg_SrIssueUnsupported, "This kind of change cannot be restored item by item (a whole-document value, a prefab relink, or a scene that could not be parsed).", "この種類の変更は項目ごとには戻せません (文書全体の値・プレハブの付け替え・解析できなかったシーン)。")
MYE_STR(AiChg_SrIssueOverrideKey, "This only marks a prefab override. Restore the field it belongs to; the mark follows.", "プレハブの上書きの印だけの変更です。対応するフィールドを戻すと、印も連動して戻ります。")
MYE_STR(AiChg_SrIssueOversize, "The value is too large to be kept, so it cannot be restored here.", "値が大きすぎて保持していないため、ここでは戻せません。")
MYE_STR(AiChg_SrIssueNoBefore, "The value from before this change is not known (a C# field that was added or removed).", "この変更の前の値が分かりません (追加・削除された C# のフィールド)。")
MYE_STR(AiChg_SrIssueUnreadable, "The recorded value cannot be read as the type this field has now.", "記録した値を、今のフィールドの型として読めません。")
MYE_STR(AiChg_SrIssueUnknownComp, "This component does not exist in the engine now.", "このコンポーネントは今のエンジンにありません。")
MYE_STR(AiChg_SrIssueUnknownField, "This field does not exist in the component now.", "このフィールドは今のコンポーネントにありません。")
MYE_STR(AiChg_SrIssueProtected, "This component cannot be added or removed here (LocalTransform or a hidden component).", "このコンポーネントはここでは追加・削除できません (LocalTransform か隠しコンポーネント)。")
MYE_STR(AiChg_SrIssueEntityMissing, "The entity is not in the open scene.", "エンティティが開いているシーンにいません。")
MYE_STR(AiChg_SrIssueCompMissing, "The entity no longer has this component.", "エンティティにこのコンポーネントがありません。")
MYE_STR(AiChg_SrIssueValueChanged, "The current value is not the recorded After (it was edited after this change).", "今の値が記録した After と違います (この変更のあとで編集されています)。")
MYE_STR(AiChg_SrIssueCompChanged, "The component differs from the recorded After (it was edited after this change).", "コンポーネントが記録した After と違います (この変更のあとで編集されています)。")
MYE_STR(AiChg_SrIssueCompExists, "This change removed the component, but the entity has a different one now.", "この変更はコンポーネントを削除しましたが、今は別の内容のものがあります。")
MYE_STR(AiChg_SrIssueEntityChanged, "The entity differs from the recorded After (it was edited after this change).", "エンティティが記録した After と違います (この変更のあとで編集されています)。")
MYE_STR(AiChg_SrIssueExtraChild, "The entity has a descendant that this change did not add (fileId {id}), so deleting it would delete that too.", "この変更が追加していない子孫がいます (fileId {id})。消すとそれも消えます。")
MYE_STR(AiChg_SrIssueEntityExists, "This change deleted the entity, but its fileId is in use now.", "この変更はエンティティを削除しましたが、今その fileId が使われています。")
MYE_STR(AiChg_SrIssueParentMissing, "The parent entity (fileId {id}) is not in the scene, so the entity cannot be put back.", "親のエンティティ (fileId {id}) がシーンにいないため、戻せません。")
MYE_STR(AiChg_SrIssueRefMissing, "A value refers to an entity (fileId {id}) that is not in the scene.", "値が参照しているエンティティ (fileId {id}) がシーンにいません。")
MYE_STR(AiChg_SrIssueCycle, "Restoring would make the entity its own ancestor (parent fileId {id}).", "戻すとエンティティが自分の祖先になります (親の fileId {id})。")
MYE_STR(AiChg_SrOpSetField, "Set {entity} {component}.{field}: {from} -> {to}", "{entity} の {component}.{field} を {from} から {to} へ戻す")
MYE_STR(AiChg_SrOpSetKey, "Set {entity} {field}: {from} -> {to}", "{entity} の {field} を {from} から {to} へ戻す")
MYE_STR(AiChg_SrOpSetHierarchy, "Move {entity}: {field} {from} -> {to}", "{entity} の {field} を {from} から {to} へ戻す")
MYE_STR(AiChg_SrOpAddComponent, "Add {component} to {entity}", "{entity} に {component} を付ける")
MYE_STR(AiChg_SrOpRemoveComponent, "Remove {component} from {entity}", "{entity} から {component} を外す")
MYE_STR(AiChg_SrOpCreate, "Re-create {entity} (fileId {id}); {n} in the subtree", "{entity} (fileId {id}) を作り直す (子孫を含め {n} 個)")
MYE_STR(AiChg_SrOpDestroy, "DELETE {entity} (fileId {id}); {n} in the subtree, all added by this change", "{entity} (fileId {id}) を削除する (子孫を含め {n} 個。この変更が追加したもの)")
MYE_STR(AiChg_SrNoteUndo, "You can undo this with Undo (Ctrl+Z).", "Undo (Ctrl+Z) で取り消せます。")
MYE_STR(AiChg_SrNoteUnsaved, "The scene becomes unsaved. Nothing is written to disk; save it yourself.", "シーンは未保存になります。ディスクには何も書きません。保存は手で行ってください。")
MYE_STR(AiChg_SrNoteDelete, "This deletes entities from the scene.", "シーンからエンティティを削除します。")
MYE_STR(AiChg_SrApplyNote, "Restoring is possible only when the current values match and nothing blocks it. Closing this window changes nothing.", "今の値が一致していて止める理由が無いときだけ復元できます。この窓を閉じても何も変わりません。")
MYE_STR(AiChg_SrResultTitle, "Scene restore result###AiChgSceneRestoreResult", "シーンの復元の結果###AiChgSceneRestoreResult")
MYE_STR(AiChg_SrDone, "Restored {n} scene change(s). Undo (Ctrl+Z) puts them back. The scene is unsaved; save it yourself.", "シーンの変更 {n} 件を戻しました。Undo (Ctrl+Z) で取り消せます。シーンは未保存です。保存は手で行ってください。")
MYE_STR(AiChg_SrAlready, "Already restored. Nothing was changed.", "既に戻っています。何も変えていません。")
MYE_STR(AiChg_SrBlocked, "Stopped before changing anything:", "何も変えずに止めました:")
MYE_STR(AiChg_SrNotReady, "Stopped before changing anything: the current scene no longer matches the record.", "何も変えずに止めました: 今のシーンが記録と合いません。")
MYE_STR(AiChg_SrPlanChanged, "Stopped before changing anything: the scene changed after the preview. Open the preview again.", "何も変えずに止めました: プレビューのあとでシーンが変わりました。もう一度プレビューを開いてください。")
MYE_STR(AiChg_SrVerifyFailed, "The values read back did not match, so the scene was put back as it was. Nothing was added to Undo.", "書いた後の読み直しが合わなかったので、シーンを元へ戻しました。Undo には何も積んでいません。")
MYE_STR(AiChg_SrNoScene, "There is no scene to restore into.", "復元するシーンがありません。")
MYE_STR(AiChg_SrRecordPending, "The restore could not be sent to the tracking service yet; it is sent again when the connection is back.", "復元の記録を追跡サービスへまだ送れていません。つながり直したら送り直します。")
MYE_STR(AiChg_SrHistoryScene, "[scene: {n} item(s)]", "[シーン: {n} 件]")
MYE_STR(AiChg_SrUndoLabel, "Restore AI change", "AI の変更を復元")

// ---- 削除されたエンティティのゴーストと Before の表示 (M104r) ----
MYE_STR(AiChg_BadgeUncertain, "Not confirmed who made this change (unknown or inferred).", "この変更を誰がしたかは未確認です (不明または推定)。")
MYE_STR(AiChg_GhostShow, "Show deleted entities as ghosts", "削除されたエンティティをゴーストで表示する")
MYE_STR(AiChg_GhostCounts, "Ghosts in the Scene view:", "Scene View のゴースト:")
MYE_STR(AiChg_GhostOmitted, "Scene view ghost limit reached. Not drawn:", "Scene View のゴーストの上限に達しました。描いていない数:")
MYE_STR(AiChg_GhostUndrawable, "Cannot show (the recorded entity is missing, too large, or unreadable):", "表示できないもの (記録が無い・大きすぎる・読めない):")
MYE_STR(AiChg_BeforeTitle, "Deleted entity (before the deletion, read only)", "削除されたエンティティ (削除の前の内容。読み取り専用)")
MYE_STR(AiChg_BeforeHint, "Click a ghost in the Scene view, or a deleted-entity row in the list. This is only a record: nothing here can be edited.", "Scene View のゴースト、または一覧の「エンティティの削除」の行をクリックすると見られます。記録を見るだけで、ここでは何も編集できません。")
MYE_STR(AiChg_BeforeName, "Name:", "名前:")
MYE_STR(AiChg_BeforeParent, "Parent fileId:", "親の fileId:")
MYE_STR(AiChg_BeforeNoParent, "(none: a root entity)", "(なし: ルートのエンティティ)")
MYE_STR(AiChg_BeforeNoBefore, "The record of this entity is not available.", "このエンティティの記録がありません。")
MYE_STR(AiChg_BeforeOversize, "The record of this entity is too large to be kept, so it cannot be shown.", "このエンティティの記録は大きすぎて保持していないため、表示できません。")
MYE_STR(AiChg_BeforeUnreadable, "The record of this entity cannot be read.", "このエンティティの記録を読めません。")
MYE_STR(AiChg_BeforeRestore, "Restore this entity...", "このエンティティを復元...")
MYE_STR(AiChg_BeforeRestoreNeedRev, "The change that deleted this entity is not known, so it cannot be restored from here.", "このエンティティを削除した変更が分からないため、ここからは復元できません。")
MYE_STR(AiChg_BeforeRestoreLoading, "Loading the change that deleted this entity...", "このエンティティを削除した変更を読み込んでいます...")
MYE_STR(AiChg_BeforeRestoreMissing, "The deleting change has no matching row (it may already be restored).", "削除した変更に該当する行がありません (既に復元済みかもしれません)。")
MYE_STR(AiChg_BeforeClose, "Close", "閉じる")
MYE_STR(AiChg_GhostNoteParent, "The parent's position is not known, so it is drawn at its local position.", "親の位置が分からないので、ローカルの位置で描いています。")
MYE_STR(AiChg_GhostNoteMesh, "The mesh is drawn with its current content (it may differ from when it was deleted).", "メッシュは今の内容で描いています (削除の時点と違うかもしれません)。")
MYE_STR(AiChg_GhostNoteNoTransform, "The record has no position, so it is drawn at the origin.", "記録に位置が無いので、原点に描いています。")
MYE_STR(Win_ScenePreview, "Before / After preview###ScenePreview", "Before / After の比較###ScenePreview")
MYE_STR(ScPv_Open, "View Before / After...", "Before / After を見る...")
MYE_STR(ScPv_OpenNotConnected, "Not connected to the tracking service.", "追跡サービスにつながっていません。")
MYE_STR(ScPv_Empty, "Open a scene change in AI Changes and press \"View Before / After...\".", "AI の変更でシーンの変更を選び、「Before / After を見る...」を押してください。")
MYE_STR(ScPv_ModeBefore, "Before", "Before")
MYE_STR(ScPv_ModeAfter, "After", "After")
MYE_STR(ScPv_ModeOverlay, "Overlay", "重ね")
MYE_STR(ScPv_ModeSide, "Side by side", "左右")
MYE_STR(ScPv_SrcRevision, "After of this change", "この変更の After")
MYE_STR(ScPv_SrcDisk, "File on disk now", "今のディスクのファイル")
MYE_STR(ScPv_FitCamera, "Fit camera", "カメラを合わせる")
MYE_STR(ScPv_Hint, "Left drag: orbit. Right / middle drag: pan. Wheel: zoom. In side by side, both images share the camera.", "左ドラッグ: 回転。右 / 中ドラッグ: 移動。ホイール: ズーム。左右の表示では、2 つの画像が同じカメラを使います。")
MYE_STR(ScPv_LabelBefore, "Before:", "Before:")
MYE_STR(ScPv_LabelAfter, "After:", "After:")
MYE_STR(ScPv_Loading, "Loading", "読み込み中")
MYE_STR(ScPv_Entities, "entities", "エンティティ")
MYE_STR(ScPv_NoRender, "Nothing to draw (this side could not be shown).", "描くものがありません (この側は表示できません)。")
MYE_STR(ScPv_FailNoContent, "This side has no content (the file did not exist before, or it was deleted).", "この側に内容がありません (ファイルが無かった、または削除されました)。")
MYE_STR(ScPv_FailUnavailable, "The recorded content is not available (missing, excluded, or expired).", "記録した内容がありません (欠けている・除外・保存期間切れ)。")
MYE_STR(ScPv_FailTooLarge, "The document is too large to preview.", "文書が大きすぎるためプレビューできません。")
MYE_STR(ScPv_FailNotConnected, "Not connected to the tracking service.", "追跡サービスにつながっていません。")
MYE_STR(ScPv_FailService, "The tracking service could not return the content.", "追跡サービスが内容を返せませんでした。")
MYE_STR(ScPv_FailMismatch, "The content did not match its recorded hash, so it is not shown.", "内容が記録のハッシュと合わないため、表示しません。")
MYE_STR(ScPv_FailDiskAbsent, "The file does not exist on disk now.", "今のディスクにファイルがありません。")
MYE_STR(ScPv_FailDiskError, "The file on disk cannot be read.", "今のディスクのファイルを読めません。")
MYE_STR(ScPv_LoadBadJson, "Not valid JSON, so it cannot be shown.", "JSON として読めないため、表示できません。")
MYE_STR(ScPv_LoadNotScene, "Not a scene document, so it cannot be shown.", "シーンの文書の形ではないため、表示できません。")
MYE_STR(ScPv_LoadVersion, "Written by a newer version of the engine, so it cannot be shown. Document version:", "このエンジンより新しい版で書かれたため、表示できません。文書の版:")
MYE_STR(ScPv_LoadTooMany, "Too many entities to preview. Entities / limit:", "エンティティが多すぎてプレビューできません。エンティティ数 / 上限:")
MYE_STR(ScPv_NoteAssets, "Assets (meshes, textures, materials, prefab bases) are drawn with their current content, which may differ from the time of this change.", "アセット (メッシュ・テクスチャ・マテリアル・プレハブのベース) は今の内容で描いています。この変更の時点とは違うことがあります。")
MYE_STR(ScPv_NoteAssetsChecking, "Checking which assets changed after this change...", "この変更のあとに変わったアセットを調べています...")
MYE_STR(ScPv_NoteAssetsChanged, "Referenced assets changed after this change (drawn with the newer content):", "この変更のあとに変わった、参照しているアセット (新しい内容で描いています):")
MYE_STR(ScPv_NoteAssetsUnknown, "Could not check whether referenced assets changed after this change.", "この変更のあとに参照しているアセットが変わったかどうかは、確かめられません。")
MYE_STR(ScPv_NoteAssetsSkipped, "Assets not checked (over the limit):", "確かめていないアセット (上限を超えた分):")
MYE_STR(ScPv_NoteManaged, "C# components are not loaded in the preview. Skipped:", "C# のコンポーネントはプレビューへ読み込んでいません。読み込まなかった数:")
MYE_STR(ScPv_NoteUnsaved, "Only the recorded content and the file on disk can be compared. Unsaved edits in the Editor are not included.", "比べられるのは記録した内容とディスクのファイルだけです。エディタの未保存の編集は含まれません。")
MYE_STR(ScPv_NoteRemoved, "Removed entities are marked where they were before the removal (not drawn as meshes).", "削除されたエンティティは、削除の前の位置に印だけを出します (メッシュは描きません)。")
MYE_STR(ScPv_NoteMarkersOmitted, "Markers not drawn (over the limit):", "印を描いていない数 (上限を超えた分):")
MYE_STR(ScPv_MarkerRemoved, "(removed)", "(削除)")

// ---- ブラウザ窓 (M105b) ----
// 数や名前を文の途中へ差し込む文面は持たない。「ラベル: 値」の形で、値はコードが足す
MYE_STR(Win_Browser,          "Browser###Browser",                     "ブラウザ###Browser")
MYE_STR(Browser_Combo,        "Browser",                               "ブラウザ")
MYE_STR(Browser_DefaultMark,  "(default)",                             "(既定)")
MYE_STR(Browser_Other,        "Other (choose exe)...",                 "その他 (exe を指定)...")
MYE_STR(Browser_Redetect,     "Re-detect",                             "再検出")
MYE_STR(Browser_CustomExe,    "Executable",                            "実行ファイル")
MYE_STR(Browser_NoExe,        "(not chosen)",                          "(未選択)")
MYE_STR(Browser_Browse,       "Browse...",                             "参照...")
MYE_STR(Browser_StartUrl,     "Start URL",                             "開始 URL")
MYE_STR(Browser_StartUrlHint, "(empty = browser default)",             "(空 = ブラウザの既定)")
MYE_STR(Browser_Launch,       "Launch",                                "起動")
MYE_STR(Browser_NoneFound,    "No browser was found. Choose an executable with \"Other\".",
                              "ブラウザが見つかりません。「その他」で実行ファイルを指定してください。")
MYE_STR(Browser_Launching,    "Launching...",                          "起動中...")
MYE_STR(Browser_SecondsSuffix, "s",                                    "秒")
MYE_STR(Browser_Cancel,       "Cancel",                                "中止")
MYE_STR(Browser_Detach,       "Detach",                                "切り離す")
MYE_STR(Browser_Close,        "Close",                                 "閉じる")
MYE_STR(Browser_HiddenByOverlap, "Hidden while a menu or another window overlaps this panel.",
                              "メニューや他の窓が重なっているため、ブラウザを隠しています。")
MYE_STR(Browser_ResultClosed, "The browser window was closed. Use Launch or Attach existing window to start again.",
                              "ブラウザの窓が閉じられました。「起動」か「既存の窓を取り込む」でやり直せます。")
MYE_STR(Browser_ResultLost,   "The browser exited (it may have crashed). Use Launch or Attach existing window to start again.",
                              "ブラウザが終了しました (落ちた可能性があります)。「起動」か「既存の窓を取り込む」でやり直せます。")
MYE_STR(Browser_ResultTimedOut, "No browser window was found in time. If the browser is already open, pick its window with \"Attach existing window\".",
                              "時間内にブラウザの窓が見つかりませんでした。すでに開いている場合は「既存の窓を取り込む」で選べます。")
MYE_STR(Browser_ResultFailed, "Could not embed the browser:",          "埋め込めませんでした:")
MYE_STR(Browser_FailMainWindow, "the editor window is not available.",  "エディタの窓がありません。")
MYE_STR(Browser_FailTargetGone, "the browser window no longer exists.", "ブラウザの窓が見つかりません。")
MYE_STR(Browser_FailNotResponding, "the browser window is not responding.", "ブラウザの窓が応答していません。")
MYE_STR(Browser_FailDpi,      "the DPI awareness differs from the editor.", "DPI 設定がエディタと違います。")
MYE_STR(Browser_FailSetParent, "Windows refused to make it a child window (permissions differ?).",
                              "Windows が子窓にすることを拒否しました (権限の違いなど)。")
MYE_STR(Browser_FailParentRemoved, "the browser took the window back out of the editor.",
                              "ブラウザが窓をエディタから外しました。")
MYE_STR(Browser_FailLaunch,   "the browser could not be started.",     "ブラウザを起動できませんでした。")
MYE_STR(Browser_Hung,         "Not responding",                        "応答なし")
MYE_STR(Browser_HungHint,     "Detach is unavailable while the browser is not responding.",
                              "ブラウザが応答していない間は切り離せません。")
MYE_STR(Browser_AttachExisting, "Attach existing window...",           "既存の窓を取り込む...")
MYE_STR(Browser_AttachNone,   "No windows of this browser were found.", "このブラウザの窓が見つかりません。")
MYE_STR(Browser_AttachNoTitle, "(no title)",                           "(タイトルなし)")

// ---- ターミナル窓 (M106d) ----
// 数や名前を文の途中へ差し込む文面は持たない。「ラベル: 値」の形で、値はコードが足す
MYE_STR(Win_Terminal,         "Terminal###Terminal",                   "ターミナル###Terminal")
MYE_STR(Term_Shell,           "Shell",                                 "シェル")
MYE_STR(Term_Restart,         "Restart",                               "再起動")
MYE_STR(Term_ClearScrollback, "Clear scrollback",                      "履歴を消去")
MYE_STR(Term_Settings,        "Settings...",                           "設定...")
MYE_STR(Term_Copy,            "Copy",                                  "コピー")
MYE_STR(Term_Paste,           "Paste",                                 "貼り付け")
MYE_STR(Term_ViewingHistory,  "Scrollback",                            "履歴")
MYE_STR(Term_SettingsShell,   "Shell",                                 "シェル")
MYE_STR(Term_SettingsShellHint, "(empty = auto-detect: pwsh, powershell, cmd)",
                              "(空 = 自動検出: pwsh → powershell → cmd)")
MYE_STR(Term_SettingsFontSize, "Font size",                            "文字サイズ")
MYE_STR(Term_SettingsScrollback, "Scrollback lines",                   "スクロールバックの行数")
MYE_STR(Term_SettingsLoadVsEnv, "Load the Visual Studio developer environment", "Visual Studio 開発者環境を読み込む")
MYE_STR(Term_SettingsApplyOnRestart, "The shell, scrollback and Visual Studio environment settings apply from the next restart.",
                              "シェル・スクロールバック・Visual Studio 環境の設定は、次の再起動から反映されます。")
MYE_STR(Term_Exited,          "The shell exited. Exit code:",          "シェルが終了しました。終了コード:")
MYE_STR(Term_StartFailed,     "Could not start the shell:",            "シェルを起動できませんでした:")
MYE_STR(Term_Unsupported,     "This Windows has no pseudo console (ConPTY needs Windows 10 1809 or later).",
                              "この Windows には疑似コンソール (ConPTY) がありません (Windows 10 1809 以降が必要です)。")
MYE_STR(Term_ShellNotFound,   "The configured shell was not found. Check the shell in Settings.",
                              "設定したシェルが見つかりません。設定のシェルを確認してください。")
MYE_STR(Term_ShellMalformed,  "The configured shell has an unclosed quote. Check the shell in Settings.",
                              "設定したシェルの引用符が閉じていません。設定のシェルを確認してください。")
MYE_STR(Term_NoAutoShell,     "No shell was found (pwsh, powershell and cmd are all missing).",
                              "シェルが見つかりません (pwsh・powershell・cmd のどれもありません)。")
MYE_STR(Term_VsEnv,           "VS environment:",                       "VS 環境:")
MYE_STR(Term_VsEnvLoading,    "Loading...",                            "読み込み中...")
MYE_STR(Term_VsEnvLoaded,     "Loaded",                                "読み込み済み")
MYE_STR(Term_VsEnvUnavailable, "Not available",                        "利用できません")
MYE_STR(Term_VsEnvOff,        "Off",                                   "無効")
MYE_STR(Term_VsEnvPending,    "Loading the Visual Studio developer environment. The shell starts when it is ready (up to 30 seconds).",
                              "Visual Studio 開発者環境を読み込んでいます。完了するとシェルが起動します (最長 30 秒)。")
MYE_STR(Term_VsEnvWarning,    "The Visual Studio developer environment could not be loaded. The shell started without it (cl and msbuild may not be found).",
                              "Visual Studio 開発者環境を読み込めませんでした。読み込まずにシェルを起動しました (cl や msbuild が見つからない場合があります)。")

// ---- GameLift 窓 (M107d) ----
MYE_STR(Win_GameLift,         "GameLift###GameLift",                   "GameLift###GameLift")
MYE_STR(GameLift_CliLine,     "AWS CLI: %s  (%s)",                     "AWS CLI: %s  (%s)")
MYE_STR(GameLift_CliNotFound, "aws.exe was not found. Install the AWS CLI v2 (winget install -e --id Amazon.AWSCLI), then press Recheck.",
                              "aws.exe が見つかりません。AWS CLI v2 を入れてください (winget install -e --id Amazon.AWSCLI)。入れたら「再確認」を押してください。")
MYE_STR(GameLift_CliVersionUnreadable, "The AWS CLI did not report a version:",
                              "AWS CLI の版を読めませんでした:")
MYE_STR(GameLift_CliTooOld,   "AWS CLI v1 is not supported (found %s). Install the AWS CLI v2.",
                              "AWS CLI v1 には対応していません (見つかった版: %s)。AWS CLI v2 を入れてください。")
MYE_STR(GameLift_Checking,    "Checking...",                           "確認中...")
MYE_STR(GameLift_NotChecked,  "Not checked yet. Press Recheck.",       "まだ確認していません。「再確認」を押してください。")
MYE_STR(GameLift_AccountLine, "Account: %s   %s",                      "アカウント: %s   %s")
MYE_STR(GameLift_NotLoggedIn, "Not signed in (no credentials, or they expired). Press \"Open aws login\", finish in that window, then press Recheck.",
                              "ログインしていません (資格情報が無いか、期限が切れています)。「aws login を開く」を押し、開いた窓で済ませてから「再確認」を押してください。")
MYE_STR(GameLift_LoginError,  "Could not check the account:",          "アカウントを確認できませんでした:")
MYE_STR(GameLift_Region,      "Region",                                "リージョン")
MYE_STR(GameLift_Recheck,     "Recheck",                               "再確認")
MYE_STR(GameLift_OpenLogin,   "Open aws login",                        "aws login を開く")
MYE_STR(GameLift_OpenLoginTip, "Opens a console that runs 'aws login'. Finish there, then press Recheck.",
                              "'aws login' を実行するコンソールを開きます。そちらで済ませてから「再確認」を押してください。")
MYE_STR(GameLift_OpenLoginFailed, "Could not open the console:",       "コンソールを開けませんでした:")
MYE_STR(GameLift_TabAnywhere, "My PC (Anywhere)###GLTabAnywhere",      "自分の PC (Anywhere)###GLTabAnywhere")
MYE_STR(GameLift_TabEc2,      "On AWS (EC2)###GLTabEc2",               "AWS 上 (EC2)###GLTabEc2")
MYE_STR(GameLift_Ec2Soon,     "The EC2 steps are not implemented yet.", "EC2 の手順はまだ実装されていません。")
MYE_STR(GameLift_FieldSuffix, "Location suffix",                       "ロケーション (接尾辞)")
MYE_STR(GameLift_FieldFleetName, "Fleet name",                         "フリート名")
MYE_STR(GameLift_FieldCompute, "Compute name",                         "コンピュート名")
MYE_STR(GameLift_FieldIp,     "IP address of this PC",                 "この PC の IP アドレス")
MYE_STR(GameLift_FieldPort,   "UDP port",                              "UDP ポート")
MYE_STR(GameLift_FieldMaxPlayers, "Max players (1-4)",                 "最大人数 (1〜4)")
MYE_STR(GameLift_BtnPrepare,  "1. Prepare...",                         "1. 準備...")
MYE_STR(GameLift_BtnStart,    "2. Start the server",                   "2. サーバを起動")
MYE_STR(GameLift_BtnJoin,     "3. Create a session and join",          "3. セッションを作って参加")
MYE_STR(GameLift_BtnStop,     "4. Stop the server",                    "4. サーバを停止")
MYE_STR(GameLift_BtnCleanup,  "5. Clean up...",                        "5. 片付け...")
MYE_STR(GameLift_StateNotDone, "not yet",                              "未")
MYE_STR(GameLift_StateRunning, "running",                              "実行中")
MYE_STR(GameLift_StateDone,   "done",                                  "済")
MYE_STR(GameLift_StateFailed, "failed",                                "失敗")
MYE_STR(GameLift_ServerLine,  "Server: %s",                            "サーバ: %s")
MYE_STR(GameLift_SrvStopped,  "stopped",                               "停止中")
MYE_STR(GameLift_SrvStarting, "starting (waiting for ProcessReady)",   "起動中 (ProcessReady 待ち)")
MYE_STR(GameLift_SrvReady,    "ready (waiting for a game session)",    "待機中 (ゲームセッションの割り当て待ち)")
MYE_STR(GameLift_SrvStopping, "stopping...",                           "停止処理中...")
MYE_STR(GameLift_SrvExited,   "exited (exit code %d)",                 "終了しました (終了コード %d)")
MYE_STR(GameLift_SrvForced,   "It did not stop within the grace period and was terminated (no ProcessEnding was sent).",
                              "猶予内に止まらなかったため強制終了しました (ProcessEnding は送られていません)。")
MYE_STR(GameLift_ClientsLine, "Clients started: %d / %d",              "起動したクライアント: %d / %d")
MYE_STR(GameLift_LogHeader,   "Server log (last lines)",               "サーバのログ (末尾)")
MYE_STR(GameLift_LogFile,     "Log file: %s",                          "ログファイル: %s")
MYE_STR(GameLift_Why_Busy,    "Another step is running.",              "別の手順を実行中です。")
MYE_STR(GameLift_Why_StatusUnknown, "Press Recheck first.",            "先に「再確認」を押してください。")
MYE_STR(GameLift_Why_CliMissing, "The AWS CLI is not available.",      "AWS CLI を使えません。")
MYE_STR(GameLift_Why_CliTooOld, "AWS CLI v2 is required.",             "AWS CLI v2 が必要です。")
MYE_STR(GameLift_Why_NotLoggedIn, "Sign in with aws login, then press Recheck.",
                              "aws login でログインしてから「再確認」を押してください。")
MYE_STR(GameLift_Why_NoRegion, "Set a region.",                        "リージョンを設定してください。")
MYE_STR(GameLift_Why_InvalidRegion, "The region is not valid (for example ap-northeast-1).",
                              "リージョンが正しくありません (例: ap-northeast-1)。")
MYE_STR(GameLift_Why_InvalidSuffix, "The location suffix takes letters, digits and '-' (up to 57 characters) and must not start with 'custom-'.",
                              "ロケーションの接尾辞は英数と '-' (57 文字まで) で、'custom-' で始めないでください。")
MYE_STR(GameLift_Why_InvalidFleetName, "The fleet name takes letters, digits, '-', '_' and '.' (up to 64 characters).",
                              "フリート名は英数と '-' '_' '.' (64 文字まで) です。")
MYE_STR(GameLift_Why_InvalidComputeName, "The compute name takes letters, digits and '-' only ('_' and '.' are rejected by AWS).",
                              "コンピュート名は英数と '-' だけです (AWS が '_' と '.' を拒みます)。")
MYE_STR(GameLift_Why_InvalidIp, "The IP address is not valid (a.b.c.d).", "IP アドレスが正しくありません (a.b.c.d)。")
MYE_STR(GameLift_Why_InvalidPort, "The port must be 1-65535.",          "ポートは 1〜65535 にしてください。")
MYE_STR(GameLift_Why_InvalidMaxPlayers, "Max players must be 1-4.",    "最大人数は 1〜4 にしてください。")
MYE_STR(GameLift_Why_NoProject, "Open a project first (Editor.exe --project <folder>).",
                              "先にプロジェクトを開いてください (Editor.exe --project <フォルダ>)。")
MYE_STR(GameLift_Why_NoGameLogic, "Build GameLogic.dll first (<project>/cache/GameLogic.dll is missing).",
                              "先に GameLogic.dll をビルドしてください (<project>/cache/GameLogic.dll がありません)。")
MYE_STR(GameLift_Why_NoServerExe, "Server.exe is not next to Editor.exe (build the Server project).",
                              "Server.exe が Editor.exe の隣にありません (Server プロジェクトをビルドしてください)。")
MYE_STR(GameLift_Why_NoRuntimeExe, "Runtime.exe is not next to Editor.exe (build the Runtime project).",
                              "Runtime.exe が Editor.exe の隣にありません (Runtime プロジェクトをビルドしてください)。")
MYE_STR(GameLift_Why_NotPrepared, "Run step 1 (Prepare) first.",       "先に 1. 準備を実行してください。")
MYE_STR(GameLift_Why_ServerRunning, "The server is already running.",  "サーバは既に動いています。")
MYE_STR(GameLift_Why_ServerNotRunning, "The server is not running.",   "サーバは動いていません。")
MYE_STR(GameLift_Why_ServerNotReady, "Wait until the server is ready (ProcessReady).",
                              "サーバが待機中 (ProcessReady) になるまで待ってください。")
MYE_STR(GameLift_Why_ClientLimit, "A client is already started for every player slot.",
                              "最大人数ぶんのクライアントを起動済みです。")
MYE_STR(GameLift_Running,     "Running: %s (%d s)",                    "実行中: %s (%d 秒)")
MYE_STR(GameLift_Cancel,      "Cancel",                                "取消")
MYE_STR(GameLift_CancelNote,  "Cancelling does not undo operations AWS has already accepted.",
                              "取消しても、AWS が受け付け済みの操作は取り消されません。")
MYE_STR(GameLift_Cancelled,   "Cancelled. Operations AWS had already accepted are not undone.",
                              "取り消しました。AWS が受け付け済みの操作は取り消されていません。")
MYE_STR(GameLift_WaitCapacity, "Waiting for the server to take a session (retry %d / %d)",
                              "サーバがセッションを受けられるようになるのを待っています (再試行 %d / %d)")
MYE_STR(GameLift_WaitSession, "Waiting for the game session to become ACTIVE (%d / %d)",
                              "ゲームセッションが ACTIVE になるのを待っています (%d / %d)")
MYE_STR(GameLift_WaitFleet,   "Waiting for the fleet to be deleted (%d / %d)",
                              "フリートが消えるのを待っています (%d / %d)")
MYE_STR(GameLift_WaitServerStop, "Stopping the server first...",       "先にサーバを停止しています...")
MYE_STR(GameLift_LastError,   "Last error",                            "直近のエラー")
MYE_STR(GameLift_Err_Credentials, "Credentials are missing or expired. Use aws login, then press Recheck.",
                              "資格情報が無いか期限切れです。aws login をやり直して「再確認」を押してください。")
MYE_STR(GameLift_Err_NotFound, "AWS: not found.",                      "AWS: 見つかりません。")
MYE_STR(GameLift_Err_Capacity, "AWS: no server process can take a session (FleetCapacityExceeded).",
                              "AWS: セッションを受けられるサーバプロセスがありません (FleetCapacityExceeded)。")
MYE_STR(GameLift_Err_Conflict, "AWS: it already exists or is in a conflicting state.",
                              "AWS: 既にあるか、競合する状態です。")
MYE_STR(GameLift_Err_Invalid, "AWS: the request was rejected.",        "AWS: リクエストが拒否されました。")
MYE_STR(GameLift_Err_NoRegion, "No region is set.",                    "リージョンが設定されていません。")
MYE_STR(GameLift_Err_Other,   "AWS CLI error.",                        "AWS CLI のエラー。")
MYE_STR(GameLift_Err_CliStart, "Could not start the AWS CLI:",         "AWS CLI を起動できませんでした:")
MYE_STR(GameLift_Err_CliTimeout, "The AWS CLI did not finish in time and was stopped.",
                              "AWS CLI が時間内に終わらず、止めました。")
MYE_STR(GameLift_Err_InvalidInput, "An input value is not valid.",     "入力値が正しくありません。")
MYE_STR(GameLift_Err_BadResponse, "Could not read the AWS CLI response:", "AWS CLI の応答を読めませんでした:")
MYE_STR(GameLift_Err_NoSdkEndpoint, "The compute has no SDK endpoint. Status:",
                              "コンピュートに SDK エンドポイントがありません。状態:")
MYE_STR(GameLift_Err_ServerStart, "Could not start Server.exe:",       "Server.exe を起動できませんでした:")
MYE_STR(GameLift_Err_ClientStart, "Could not start Runtime.exe:",      "Runtime.exe を起動できませんでした:")
MYE_STR(GameLift_Err_CapacityGiveUp, "Gave up waiting for the server to take a session (FleetCapacityExceeded). Check the server log.",
                              "サーバがセッションを受けられるようになるのを待ちきれませんでした (FleetCapacityExceeded)。サーバのログを確認してください。")
MYE_STR(GameLift_Err_SessionNotActive, "The game session did not become ACTIVE:",
                              "ゲームセッションが ACTIVE になりませんでした:")
MYE_STR(GameLift_Err_SessionTimeout, "The game session did not become ACTIVE in time.",
                              "ゲームセッションが時間内に ACTIVE になりませんでした。")
MYE_STR(GameLift_Err_FleetTimeout, "The fleet was not deleted in time. Press Clean up again later.",
                              "フリートが時間内に消えませんでした。しばらくしてからもう一度「片付け」を押してください。")
MYE_STR(GameLift_ConfirmPrepareTitle, "Create AWS resources###GLConfirmPrepare", "AWS にリソースを作ります###GLConfirmPrepare")
MYE_STR(GameLift_ConfirmCleanupTitle, "Delete AWS resources###GLConfirmCleanup", "AWS のリソースを削除します###GLConfirmCleanup")
MYE_STR(GameLift_ConfirmPrepareIntro, "Creates these in region %s. Resources that already exist are reused:",
                              "リージョン %s に次を作ります。既にあるものは作りません:")
MYE_STR(GameLift_ConfirmLocation, "Location   %s",                     "ロケーション   %s")
MYE_STR(GameLift_ConfirmFleet, "Fleet      %s",                        "フリート       %s")
MYE_STR(GameLift_ConfirmCompute, "Compute    %s  (IP %s)",             "コンピュート   %s  (IP %s)")
MYE_STR(GameLift_ConfirmPrepareNote, "No EC2 instance is started. This window does not show GameLift's charges for Anywhere fleets; see the AWS pricing page.",
                              "EC2 のインスタンスは起動しません。Anywhere フリートの GameLift の料金はこの窓では示しません。AWS の料金ページを確認してください。")
MYE_STR(GameLift_ConfirmCleanupIntro, "Deletes these from region %s. This cannot be undone:",
                              "リージョン %s から次を削除します。元に戻せません:")
MYE_STR(GameLift_ConfirmFleetNone, "(no fleet saved)",                 "(保存済みのフリートなし)")
MYE_STR(GameLift_ConfirmCleanupNote, "A running local server is stopped first. Deleting the fleet takes a few minutes.",
                              "動いているローカルのサーバは先に止めます。フリートの削除には数分かかります。")
MYE_STR(GameLift_ConfirmCreate, "Create",                              "作成")
MYE_STR(GameLift_ConfirmDelete, "Delete",                              "削除")
MYE_STR(GameLift_ConfirmAbort, "Abort",                                "やめる")

// ---- ルック窓 (M109f) ----
MYE_STR(Win_Look, "Look###Look", "ルック###Look")
MYE_STR(Insp_FxStackKindSurface, "Surface", "表面")
MYE_STR(Insp_FxStackKindUnknown, "Unknown", "不明")
MYE_STR(Insp_FxStackKeptRaw, "(kept as is)", "(そのまま保持)")
MYE_STR(Insp_FxStackUnsavedApplied, "Applied from the Look window; not saved to the file yet.", "ルック窓で適用済み。ファイルには未保存です。")
MYE_STR(Look_ScopeAll, "All", "全体")
MYE_STR(Look_ScopeTag, "Tag", "タグ")
MYE_STR(Look_ScopeUnknown, "Unknown", "不明")
MYE_STR(Look_CatStylize, "Stylize", "絵作り")
MYE_STR(Look_CatColor, "Color", "色")
MYE_STR(Look_CatLens, "Lens", "レンズ")
MYE_STR(Look_CatLight, "Light", "光")
MYE_STR(Look_CatMotion, "Motion", "動き")
MYE_STR(Look_Bi_Exposure, "Exposure / Tonemap", "露出 / トーンマップ")
MYE_STR(Look_Bi_Bloom, "Bloom", "ブルーム")
MYE_STR(Look_Bi_Fxaa, "FXAA", "FXAA")
MYE_STR(Look_Bi_Chrom, "Chromatic aberration", "色収差")
MYE_STR(Look_Bi_Vignette, "Vignette", "ビネット")
MYE_STR(Look_Bi_Color, "Color grading", "カラー")
MYE_STR(Look_Bi_Lut, "LUT", "LUT")
MYE_STR(Look_Bi_AutoExposure, "Auto exposure", "自動露出")
MYE_STR(Look_Bi_Dof, "Depth of field", "被写界深度")
MYE_STR(Look_Bi_MotionBlur, "Motion blur", "モーションブラー")
MYE_STR(Look_Bi_Godray, "God rays", "ゴッドレイ")
MYE_STR(Look_Bi_Ssao, "SSAO", "SSAO")
MYE_STR(Look_Bi_Ssr, "SSR", "SSR")
MYE_STR(Look_Bi_Taa, "TAA", "TAA")
MYE_STR(Look_Bi_Froxel, "Volumetric fog", "ボリュームフォグ")
MYE_STR(Look_Note_Lut, "Set the LUT texture in the Inspector.", "LUT テクスチャはインスペクターで指定します。")
MYE_STR(Look_P_Exposure, "Exposure", "露出")
MYE_STR(Look_P_Threshold, "Threshold", "しきい値")
MYE_STR(Look_P_Intensity, "Intensity", "強さ")
MYE_STR(Look_P_Strength, "Strength", "強さ")
MYE_STR(Look_P_Radius, "Radius", "半径")
MYE_STR(Look_P_Saturation, "Saturation", "彩度")
MYE_STR(Look_P_Contrast, "Contrast", "コントラスト")
MYE_STR(Look_P_ColorFilter, "Color filter", "カラーフィルター")
MYE_STR(Look_P_Speed, "Speed", "速さ")
MYE_STR(Look_P_Min, "Min", "最小")
MYE_STR(Look_P_Max, "Max", "最大")
MYE_STR(Look_P_MaxBlur, "Max blur", "最大ぼかし")
MYE_STR(Look_P_FocusDistance, "Focus distance", "焦点距離")
MYE_STR(Look_P_FocusRange, "Focus range", "焦点範囲")
MYE_STR(Look_P_MaxPixels, "Max pixels", "最大ピクセル")
MYE_STR(Look_P_Decay, "Decay", "減衰")
MYE_STR(Look_P_MaxRoughness, "Max roughness", "最大粗さ")
MYE_STR(Look_P_Feedback, "Feedback", "フィードバック")
MYE_STR(Look_P_Density, "Density", "密度")
MYE_STR(Look_P_Anisotropy, "Anisotropy", "異方性")
MYE_STR(Look_Apply, "Apply", "適用")
MYE_STR(Look_Revert, "Revert", "戻す")
MYE_STR(Look_Save, "Save scene", "保存")
MYE_STR(Look_Target, "Target camera: %s", "対象カメラ: %s")
MYE_STR(Look_NoCamera, "No camera in the scene. Add a Camera to use the Look window.", "シーンにカメラがありません。カメラを置くとルックを編集できます。")
MYE_STR(Look_Changes, "%d trial change(s)", "試し中の変更 %d 件")
MYE_STR(Look_TrialBadge, "Trial", "試し中")
MYE_STR(Look_SecBuiltin, "Built-in post", "組み込みポスト")
MYE_STR(Look_SecSurface, "Surface (per object)", "表面 (物ごと)")
MYE_STR(Look_SecPost, "Post (whole screen / group)", "ポスト (画面 / グループ)")
MYE_STR(Look_HintSurface, "No surface rows. Add one to restyle objects.", "表面の行はありません。追加すると物の見た目を変えられます。")
MYE_STR(Look_HintPost, "No post rows. Add one to process the whole screen.", "ポストの行はありません。追加すると画面全体を加工できます。")
MYE_STR(Look_Add, "Add...", "追加...")
MYE_STR(Look_Delete, "Delete", "削除")
MYE_STR(Look_Duplicate, "Duplicate", "複製")
MYE_STR(Look_MoveUp, "Move up", "上へ")
MYE_STR(Look_MoveDown, "Move down", "下へ")
MYE_STR(Look_RevertRow, "Revert row", "この行を戻す")
MYE_STR(Look_ResetDefaults, "Reset to defaults", "既定値へ戻す")
MYE_STR(Look_Scope, "Scope", "範囲")
MYE_STR(Look_Group, "Group", "グループ")
MYE_STR(Look_Insertion, "Insertion", "挿入点")
MYE_STR(Look_Dilate, "Mask dilate (px)", "マスクの広げ幅 (px)")
MYE_STR(Look_DeferredOnly, "Deferred only", "Deferred のみ")
MYE_STR(Look_DeferredOnlyTip, "Has no effect in Forward rendering.", "Forward 描画では効きません。")
MYE_STR(Look_ResultInGame, "The result appears in the Game view.", "結果は Game ビューに出ます。")
MYE_STR(Look_OpenGame, "Open Game view", "Game ビューを開く")
MYE_STR(Look_ShaderError, "Shader error: %s", "シェーダーのエラー: %s")
MYE_STR(Look_LibTitle, "Add to Look", "ルックへ追加")
MYE_STR(Look_LibStandard, "Standard", "標準")
MYE_STR(Look_LibCustom, "Custom", "自作")
MYE_STR(Look_LibEmptyStandard, "No standard items yet.", "標準の項目はまだありません。")
MYE_STR(Look_LibEmptyCustom, "No custom shaders. Put *.surface.hlsl / *.post.hlsl under assets\\shaders.", "自作のシェーダーはありません。assets\\shaders に *.surface.hlsl / *.post.hlsl を置いてください。")
MYE_STR(Look_DupCustom, "Duplicate to custom", "複製して自作にする")
MYE_STR(Look_OpenEditor, "Open in editor", "エディタで開く")
MYE_STR(Look_DupFailed, "Could not duplicate the shader.", "シェーダーを複製できませんでした。")
MYE_STR(Look_StdPixelate, "Pixelate", "ピクセル化")
MYE_STR(Look_StdPixelateDesc, "Fills each block of pixels with one color. Looks coarser at lower resolutions.", "画面を正方形のブロックに分け、ブロックごとに 1 色で塗ります。解像度が低いほど粗く見えます。")
MYE_STR(Look_StdPosterize, "Posterize", "ポスタライズ")
MYE_STR(Look_StdPosterizeDesc, "Reduces each color channel to a few levels, like a screen print.", "色を数段階にまとめ、シルクスクリーンのような平坦な色にします。")
MYE_STR(Look_StdDither, "Dither (Bayer)", "ディザ (Bayer)")
MYE_STR(Look_StdDitherDesc, "Reduces colors with an ordered dither pattern, so gradients become dot patterns.", "少ない色数でも、規則的な点の密度で階調を表します。")
MYE_STR(Look_StdGrayscale, "Grayscale / Sepia", "グレー / セピア")
MYE_STR(Look_StdGrayscaleDesc, "Turns the picture gray, or sepia-toned. Amount blends with the original.", "絵をグレーまたはセピア調にします。量で元の絵と混ぜられます。")
MYE_STR(Look_StdOutline, "Outline (depth)", "輪郭線 (深度)")
MYE_STR(Look_StdOutlineDesc, "Draws lines where the depth jumps. Needs depth, so it does nothing without it. Transparent objects get no line.", "深度が大きく変わる所に線を引きます。深度が無い経路では何もしません。透明な物には線が出ません。")
MYE_STR(Look_StdSharpen, "Sharpen", "シャープ")
MYE_STR(Look_StdSharpenDesc, "Emphasizes edges and fine detail. Too strong leaves bright fringes.", "輪郭と細部を強調します。強すぎると縁に白い滲みが出ます。")
MYE_STR(Look_StdHalftone, "Halftone", "ハーフトーン")
MYE_STR(Look_StdHalftoneDesc, "Lays colored dots and black dots over white paper so the picture looks printed. Heavy at small dot sizes.", "白い紙に色の網点と黒の網点を重ね、印刷物のように見せます。")
MYE_STR(Look_StdKuwahara, "Oil painting", "油絵風")
MYE_STR(Look_StdKuwaharaDesc, "Paints flat patches while keeping edges. Heavy: the cost grows with the radius.", "輪郭を残したまま塗りつぶして油絵のようにします。重く、半径が大きいほど遅くなります。")
MYE_STR(Look_StdLensDistortion, "Lens distortion", "レンズ歪み")
MYE_STR(Look_StdLensDistortionDesc, "Bulges or pinches the picture like a lens. Placed before tone mapping.", "レンズのように絵を樽型または糸巻き型に歪めます。トーンマップの前に入ります。")
MYE_STR(Look_StdRadialBlur, "Radial blur", "放射ブラー")
MYE_STR(Look_StdRadialBlurDesc, "Blurs toward a center point, for a speed or impact feel. Placed before tone mapping.", "中心へ向かってぼかし、速度や衝撃の感じを出します。トーンマップの前に入ります。")
MYE_STR(Look_StdHueShift, "Hue shift / Invert", "色相シフト / 反転")
MYE_STR(Look_StdHueShiftDesc, "Rotates the hue, or inverts the colors into a negative.", "色相を回します。反転でネガにもできます。")
MYE_STR(Look_StdFilmGrain, "Film grain", "フィルムグレイン")
MYE_STR(Look_StdFilmGrainDesc, "Adds fine noise that changes over time. The same time gives the same picture.", "時間で変わる細かいノイズを足します。同じ時刻なら同じ絵になります。")
MYE_STR(Look_StdToon, "Toon", "トゥーン")
MYE_STR(Look_StdToonDesc, "Flat cel shading in a few steps, with a rim and a highlight. Ignores the scene's light strength.", "光の当たり方を数段に塗り分けます。縁の光とハイライトつき。シーンの光の強さには依りません。")
MYE_STR(Look_StdRim, "Rim glow", "リム発光")
MYE_STR(Look_StdRimDesc, "Normal sun lighting, with edges that face away from the camera glowing.", "通常の太陽光で塗り、視線に対して斜めの縁を光らせます。暗い場面でも輪郭が浮かびます。")
MYE_STR(Look_StdDissolve, "Dissolve", "ディゾルブ")
MYE_STR(Look_StdDissolveDesc, "Eats the surface away with noise, with a glowing edge. Shadows still fall where it is eaten away.", "ノイズで欠けていき、境目が光ります。欠けた部分にも影は落ちます。")
MYE_STR(Look_StdUvScroll, "UV scroll", "UV スクロール")
MYE_STR(Look_StdUvScrollDesc, "Scrolls the texture over time. A stripe pattern shows the flow on a plain texture.", "テクスチャを時間で流します。無地でも流れが見えるよう縞を重ねられます。")
MYE_STR(Look_StdPulse, "Emission pulse", "発光の脈動")
MYE_STR(Look_StdPulseDesc, "Adds a glow that pulses between a low and a high intensity.", "弱い光と強い光の間を脈打つ発光を足します。警告灯や魔法の核に。")
MYE_STR(Look_StdWobble, "Wobble", "頂点の揺れ")
MYE_STR(Look_StdWobbleDesc, "Waves the vertices like jelly. Shadows follow. Raise the bounds padding with the amplitude.", "頂点をゼリーのように波打たせます。影も一緒に動きます。振幅を上げたら境界の余白も広げます。")
MYE_STR(Look_StdTriplanar, "Triplanar", "トライプラナー")
MYE_STR(Look_StdTriplanarDesc, "Projects the texture from three directions, so it needs no UVs and does not stretch.", "テクスチャを 3 方向から投影します。UV が無くても、引き伸ばされても歪みません。")
MYE_STR(Look_StdMatcap, "Matcap", "マットキャップ")
MYE_STR(Look_StdMatcapDesc, "Shades with a picture of a lit sphere. Looks solid without any light. A built-in sphere is used by default.", "光を当てた球の絵で陰影を付けます。ライトが無くても立体に見えます。既定は内蔵の絵です。")
MYE_STR(Look_StdHologram, "Hologram", "ホログラム")
MYE_STR(Look_StdHologramDesc, "A see-through glowing figure with scanlines and flicker. Drawn as transparent by default.", "走査線とちらつきのある半透明の光る像です。追加すると半透明で描かれます。")
MYE_STR(Look_BaseChanged, "The applied look changed outside this window.", "適用中のルックがこの窓の外で変わりました。")
MYE_STR(Look_PlayRefuse, "Not available during Play.", "Play 中は使えません。")
MYE_STR(Look_Targets, "Targets: %d / Excluded: %d", "対象 %d / 除外 %d")
MYE_STR(Look_TargetsUnknown, "Targets: - (Game view is hidden)", "対象 — (Game ビューが非表示)")
MYE_STR(Look_Detached, "The target camera changed. These trial changes belong to \"%s\" and are not shown.", "対象のカメラが変わりました。この試しは「%s」のもので、描画には使っていません。")
MYE_STR(Look_DetachedRevert, "Discard the trial and reload", "試しを捨てて読み直す")
MYE_STR(Look_DetachedApplyRefuse, "Cannot apply: the target camera is not the one these changes belong to. Switch back to the original camera, or discard the trial.", "適用できません: 対象のカメラが、この試しの元のカメラではありません。元のカメラに戻すか、試しを捨ててください。")
MYE_STR(Look_TargetsAll,"Targets: all objects (excluded: %d)", "対象: 全部 (除外 %d)")
MYE_STR(Look_AssignGroup, "Assign selection to group", "選択をグループへ割り当て")
MYE_STR(Look_Assign, "Assign", "割り当てる")
MYE_STR(Look_Unassign, "Unassign", "外す")
MYE_STR(Look_ConfirmTitle, "Unapplied look###LookConfirm", "未適用のルック###LookConfirm")
MYE_STR(Look_ConfirmBody, "The look has trial changes that are not applied.", "試し中の変更が適用されていません。")
MYE_STR(Look_Discard, "Discard", "破棄")
MYE_STR(Look_ApplyFailed, "Could not apply the look.", "ルックを適用できませんでした。")
MYE_STR(Look_Applied, "Look applied.", "ルックを適用しました。")
MYE_STR(Look_FxStackFile, "Look file: %s", "ルックのファイル: %s")
MYE_STR(Look_FxStackNone, "Look file: (created on apply)", "ルックのファイル: (適用時に作成)")
MYE_STR(Look_Unsaved, "(unsaved)", "(未保存)")
MYE_STR(Look_SaveFailed, "Could not save the look file.", "ルックのファイルを保存できませんでした。")
MYE_STR(Look_Enabled, "Enabled", "有効")
MYE_STR(Look_Shader, "Shader", "シェーダー")
MYE_STR(Look_Transparent, "Force transparent", "強制的に透明")
MYE_STR(Look_ExcludedNote, "Some objects are excluded (custom / skinned).", "除外された物があります (自作マテリアル / スキン)。")
MYE_STR(Look_Properties, "Properties", "プロパティ")
MYE_STR(Look_NoProps, "No properties.", "プロパティはありません。")
MYE_STR(Look_Pick, "Select a row.", "行を選んでください。")
MYE_STR(Look_Skinned, "skinned: %d", "スキン %d")
MYE_STR(Look_ScopeTagPick, "Tag", "タグ")
MYE_STR(Look_Revert_Builtin, "Revert", "戻す")
MYE_STR(Look_PreviewTip, "Shader preview", "シェーダーのプレビュー")
MYE_STR(Look_Rows, "%d row(s)", "%d 行")
MYE_STR(Look_Selected, "%d selected / %d in the group (whole scene)", "選択 %d 件 / グループ全体 %d 件")
MYE_STR(Look_P_Tonemap, "Tonemap", "トーンマップ")
MYE_STR(Look_Tm_Off, "None (pass-through)", "なし (そのまま)")
MYE_STR(Look_Tm_Aces, "ACES", "ACES")
MYE_STR(Look_Tm_Reinhard, "Reinhard", "Reinhard")
MYE_STR(Look_NoShader, "(no shader)", "(シェーダー未指定)")
MYE_STR(Look_ErrNotFound, "Shader not found or failed: ", "シェーダーが無い / 読めません: ")
MYE_STR(Look_ErrCompile, "Compile failed", "コンパイルに失敗しました")
MYE_STR(Look_InheritBase, "Inherit base material", "元のマテリアルを引き継ぐ")
MYE_STR(Look_InheritBaseTip, "Carries the original material's color and textures into same-named properties (_BaseColor, _MainTex ...).", "元のマテリアルの色・テクスチャを同名のプロパティ (_BaseColor / _MainTex など) へ引き継ぎます。")
MYE_STR(Look_IncludeCustom, "Include custom surface materials", "自作サーフェスのマテリアルにも掛ける")
MYE_STR(Look_IncludeCustomTip, "By default objects that already use their own surface shader are left alone. Turn on to override them too.", "既定では、すでに自作のサーフェスシェーダーを使う物は対象外です。オンにすると上書きします。")
MYE_STR(Look_DoubleSided, "Double-sided", "両面描画")
MYE_STR(Look_DoubleSidedTip, "Draws back faces too (for thin meshes such as leaves or cloth).", "裏面も描きます (葉・布のような薄いメッシュ向け)。")
MYE_STR(Look_BoundsPadding, "Bounds padding", "境界の余白")
MYE_STR(Look_BoundsPaddingTip, "Extra margin added to the culling / shadow bounds, for shaders that move vertices outward.", "頂点を外へ動かすシェーダー用に、カリング・影の境界へ足す余白です。")
MYE_STR(Look_PaddingSuggest, "The padding is small for this amplitude; the shape may be cut off at its edges. Suggested:", "この振幅には余白が小さく、形の端が欠けることがあります。提案:")
MYE_STR(Look_PaddingApply, "Use suggested padding", "提案の余白にする")
MYE_STR(Look_TransparentTip, "Draws objects as transparent even if their material is opaque (hologram, ghost ...).", "元が不透明でも半透明として描きます (ホログラム・ゴースト等)。")
MYE_STR(Look_InsBeforeTonemap, "Before tonemap (HDR)", "トーンマップ前 (HDR)")
MYE_STR(Look_InsAfterTonemap, "After tonemap (LDR)", "トーンマップ後 (LDR)")
MYE_STR(Look_InsertionTip, "Where in the post chain this pass runs.", "ポストの処理順のどこで実行するかです。")
MYE_STR(Look_DilateTip, "Grows the group mask outward so the effect does not cut off at object edges.", "効果が物の縁で途切れないよう、グループのマスクを外へ広げます。")
MYE_STR(Look_ComputeRows, "Kept as is: %d compute / unknown (edit in the Inspector)", "そのまま保持: コンピュート / 不明 %d件 (編集はインスペクターで)")
MYE_STR(Look_Compare, "Compare", "比較")
MYE_STR(Look_CompareTip, "Splits the Game view: the applied look on the left, the trial on the right. Drag the divider to move it.", "Game ビューを分割し、左に適用中・右に試しを並べます。分割線をドラッグして動かせます。")
MYE_STR(Look_AppliedLabel, "Applied", "適用中")
MYE_STR(Look_ShowInScene, "Show look", "ルックを表示")
MYE_STR(Look_ShowInSceneAlso, "Also show in Scene view", "Scene ビューにも出す")
MYE_STR(Look_ShowInSceneTip, "Shows the look target camera's post effects and surface overrides in this view too. With distortion-type post effects, click positions can drift from what you see.", "ルック対象カメラのポストと表面の上書きをこのビューにも出します。歪み系のポストではクリック位置と見た目がずれることがあります。")
MYE_STR(Type_Font, "Font", "フォント")
