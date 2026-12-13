using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;

namespace MyeScripting
{
    // ---- ネイティブ POD とバイナリ互換の値型 (Shared/MathPod.h と一致) ----

    [StructLayout(LayoutKind.Sequential)]
    public struct MyeEntityId
    {
        public uint Index;
        public uint Generation;
        public bool IsNull => Index == 0xFFFFFFFFu;
        public static MyeEntityId Null => new MyeEntityId { Index = 0xFFFFFFFFu, Generation = 0 };
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct MyeVec2
    {
        public float X, Y;
        public MyeVec2(float x, float y) { X = x; Y = y; }
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct MyeVec3
    {
        public float X, Y, Z;
        public MyeVec3(float x, float y, float z) { X = x; Y = y; Z = z; }
        public static MyeVec3 operator +(MyeVec3 a, MyeVec3 b) => new MyeVec3(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
        public static MyeVec3 operator -(MyeVec3 a, MyeVec3 b) => new MyeVec3(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
        public static MyeVec3 operator *(MyeVec3 a, float s) => new MyeVec3(a.X * s, a.Y * s, a.Z * s);
        public static MyeVec3 operator *(float s, MyeVec3 a) => new MyeVec3(a.X * s, a.Y * s, a.Z * s);
        public static readonly MyeVec3 Zero = new MyeVec3(0, 0, 0);
        public static readonly MyeVec3 One = new MyeVec3(1, 1, 1);
        public static readonly MyeVec3 Up = new MyeVec3(0, 1, 0);
        public static readonly MyeVec3 Right = new MyeVec3(1, 0, 0);
        public static readonly MyeVec3 Forward = new MyeVec3(0, 0, 1);
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct MyeVec4
    {
        public float X, Y, Z, W;
        public MyeVec4(float x, float y, float z, float w) { X = x; Y = y; Z = z; W = w; }
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct MyeQuat
    {
        public float X, Y, Z, W;
        public MyeQuat(float x, float y, float z, float w) { X = x; Y = y; Z = z; W = w; }
        public static readonly MyeQuat Identity = new MyeQuat(0, 0, 0, 1);
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct MyeColor
    {
        public float R, G, B, A;
        public MyeColor(float r, float g, float b, float a) { R = r; G = g; B = b; A = a; }
    }

    // Shared/EngineAPI.h の MyeRaycastHit と同一レイアウト
    [StructLayout(LayoutKind.Sequential)]
    public struct MyeRaycastHit
    {
        public MyeEntityId Entity;
        public MyeVec3 Point;
        public MyeVec3 Normal;
        public float Distance;
    }

    // Shared/EngineAPI.h の MyeFieldImpulse と同一レイアウト (v35、M96d)。C# からは積めない (FieldAddImpulse は常に 0)
    [StructLayout(LayoutKind.Sequential)]
    public struct MyeFieldImpulse
    {
        public MyeVec3 Pos;
        public MyeVec3 Dir;
        public float Radius;
        public float Speed;
        public float ConeDeg;
        public float DensityDelta;
        public float TrailDepth;
        public float Ripple;
        public int Shape;
    }

    // Shared/EngineAPI.h の MyeFieldSample と同一レイアウト (v35、M96d)
    [StructLayout(LayoutKind.Sequential)]
    public struct MyeFieldSample
    {
        public MyeVec3 Velocity;
        public float Density;
        public float Trail;
        public float Ripple;
        public MyeEntityId Field;
    }

    // Shared/EngineAPI.h の MyeContactInfo と同一レイアウト (v14、M59k)
    [StructLayout(LayoutKind.Sequential)]
    public struct MyeContactInfo
    {
        public MyeEntityId Other;
        public MyeVec3 Point;   // 代表接触点 (ワールド)
        public MyeVec3 Normal;  // 相手→自分
        public float Impulse;   // その tick の法線インパルス合計 [N*s]
    }

    // v23 (M81f): NetGetSystemEvent の出力 (EngineAPI.h の MyeNetSystemEvent と同一レイアウト)
    [StructLayout(LayoutKind.Sequential)]
    internal struct MyeNetSystemEvent
    {
        public ulong EventSeq;
        public ulong PlayerId;
        public uint Kind;
        public uint Lane;
    }

    // v24 (M82i): NavGetAgentState の出力 (EngineAPI.h の MyeNavAgentState と同一レイアウト)
    [StructLayout(LayoutKind.Sequential)]
    public struct MyeNavAgentState
    {
        public int Status;              // 0 Idle / 1 Moving / 2 Arrived / 3 NoPath / 4 OnLink / 5 Inactive / 6 Stuck
        public float RemainingDistance; // 経路に沿った残りの距離の見積り [m]
        public int PathPartial;         // 1 = 目的地まで届かず、届く限りの最寄りへ向かっている
        public MyeVec3 Velocity;        // CharacterController.velocity
    }

    // v25 (M83b): PerceptionGet の出力 (EngineAPI.h の MyePercept と同一レイアウト、64 バイト)
    // Senses のビット: 1 視覚 / 2 聴覚 / 4 ダメージ / 8 接触
    [StructLayout(LayoutKind.Sequential)]
    public struct MyePercept
    {
        public MyeEntityId Target;     // 相手。名乗らない音は無効なハンドル
        public ulong LastSensedTick;   // 最後に知覚した tick
        public uint CurrentSenses;     // この tick に知覚した感覚 (0 = 記憶だけ)
        public uint LastSenses;        // 最後に知覚した tick の感覚
        public MyeVec3 LastSensedPos;  // 最後に知覚した位置
        public float Strength;         // 最後に知覚した強さ
        public MyeVec3 Velocity;       // 視覚で続けて見た位置から求めた速度
        public MyeVec3 PredictedPos;   // 見失った後の予測位置
    }

    // v26 (M84d2): NavCalculatePath の出力 / NavSetPath の入力 (EngineAPI.h の MyeNavPath と同一レイアウト、4112 バイト)。
    // Unity の NavMeshPath。ポリゴン列は不透明 (NavSetPath に渡すためだけ)。角は Corner(i) で読む
    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct MyeNavPath
    {
        public const int MaxPolys = 256;
        public const int MaxCorners = 256;
        public int Status;       // 0 = 無効 / 1 = 目的地まで届く / 2 = 部分経路
        public int AgentTypeId;
        public int PolyCount;
        public int CornerCount;
        public MyeVec3 End;      // 終点 (部分経路なら届く限りの最寄り)
        internal fixed uint Polys[MaxPolys];
        internal fixed float Corners[MaxCorners * 3];

        // i 番目の角 (0 = Agent の位置)。範囲外は 0
        public MyeVec3 Corner(int i)
        {
            if (i < 0 || i >= CornerCount || i >= MaxCorners) return MyeVec3.Zero;
            return new MyeVec3(Corners[i * 3], Corners[i * 3 + 1], Corners[i * 3 + 2]);
        }
    }

    // v24 (M82i): NavRaycast の出力 (EngineAPI.h の MyeNavRaycastHit と同一レイアウト)
    [StructLayout(LayoutKind.Sequential)]
    public struct MyeNavRaycastHit
    {
        public int Hit;         // 1 = ナビメッシュの縁で止まった / 0 = 終点まで歩けた
        public MyeVec3 Point;   // 止まった点 (Hit = 0 なら終点)
        public MyeVec3 Normal;  // 壁の法線 (水平)
        public float Distance;  // 吸着した始点から Point までの距離 [m]
    }

    // v27 (M85k): ブラックボードの値 (EngineAPI.h の MyeBbValue と同一レイアウト、40 バイト)。
    // Type: 0 Bool / 1 Int / 2 Float / 3 Vector / 4 Entity。使う欄は Type で決まる。IsSet = 0 は未設定
    [StructLayout(LayoutKind.Sequential)]
    internal struct MyeBbValue
    {
        public int Type;
        public int IsSet;
        public int B;
        public int I;
        public float F;
        public MyeVec3 Vec3;
        public MyeEntityId Entity;
    }

    // v27: BtSendEvent のペイロード (EngineAPI.h の MyeBtEventPayload と同一レイアウト)
    [StructLayout(LayoutKind.Sequential)]
    internal struct MyeBtEventPayload
    {
        public MyeVec3 Vec3;
        public float Value;
        public int IntValue;
    }

    // v27: BtGetEvent の出力 (EngineAPI.h の MyeBtEvent と同一レイアウト、48 バイト)
    [StructLayout(LayoutKind.Sequential)]
    internal struct MyeBtEvent
    {
        public ulong NameHash;
        public MyeEntityId Sender;
        public MyeEntityId Target;   // 無効なハンドル = 全体宛て
        public MyeVec3 Vec3;
        public float Value;
        public int IntValue;
        public uint Seq;
    }

    // v28 (M89c): AnimatorGetParam の出力 (EngineAPI.h の MyeAnimatorParam と同一レイアウト)。
    // Type: 0 Int / 1 Float / 2 Bool / 3 Trigger。Float は F、他は I (Bool / Trigger は 0 / 1)
    [StructLayout(LayoutKind.Sequential)]
    internal struct MyeAnimatorParam
    {
        public int Type;
        public int I;
        public float F;
    }

    // v28 (M89c): AnimatorGetState の出力 (EngineAPI.h の MyeAnimatorState と同一レイアウト、40 バイト)。時刻は tick
    [StructLayout(LayoutKind.Sequential)]
    public struct MyeAnimatorState
    {
        public ulong StateNameHash;        // 今のステート名の NameHash。名前と比べるときは IsIn を使う
        public ulong TransitionToNameHash; // 遷移先のステート名の NameHash。遷移中でなければ 0
        public int StateIndex;
        public int StateTimeTicks;
        public int TransitionTo;           // 遷移先の index。-1 = 遷移していない
        public int TransitionTick;
        public int TransitionDuration;
        public int TransitionToTime;

        public bool InTransition => TransitionTo >= 0;
        public bool IsIn(string stateName) => StateNameHash == Engine.NameHash(stateName);
    }

    // v29 (M91e): Compute.ForEach のカーネル表 (EngineAPI.h の MyeKernelBuffer / MyeKernelArg / MyeKernelDesc / MyeComputeDecl と同一レイアウト)。
    // C# の CPU 版は [UnmanagedCallersOnly] のレンジ関数 (Range) を ComputeRegisterManagedKernels で登録する (sub-06)
    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct MyeKernelBuffer
    {
        public void* Data;
        public uint Count;
        public uint Stride;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct MyeKernelArg
    {
        public byte* Name;     // HLSL の変数名 (UTF-8、終端 0)
        public uint Stride;
        public uint Writable;  // 1 = RW、0 = RO
    }

    // 40 バイト
    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct MyeKernelDesc
    {
        public byte* Name;
        public ulong SourceHash;
        public uint ParamsSize;
        public uint ArgCount;
        public MyeKernelArg* Args;
        public delegate* unmanaged<void*, MyeKernelBuffer*, uint, uint, uint, void> Range;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct MyeComputeDecl
    {
        public byte* ScriptType;
        public uint KernelNameCount;
        public byte** KernelNames;
    }

    // v16 (M70c): GetUIRect の出力。**キャンバス座標** (基準 1920x1080、M70b)
    [StructLayout(LayoutKind.Sequential)]
    internal struct MyeUIRect
    {
        public float X;
        public float Y;
        public float W;
        public float H;
    }

    // ---- ネイティブ C ABI テーブル (Shared/EngineAPI.h の MyeEngineApi と同一レイアウト) ----
    // フィールド順は EngineAPI.h と厳密に一致させること (tools\check_rules.ps1 規則 11 が
    // 順序・件数・名前・引数個数を機械照合する)。
    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct MyeEngineApi
    {
        // このミラーが前提にする EngineAPI.h の MYE_API_VERSION (M93a)。Bootstrap.Initialize が
        // 受け取った表の Version と照合し、違えば C# レーンを起動しない — 位置ベースのミラーは
        // 版がずれると全スロットが黙って別関数を指すため、静的照合 (規則 11) だけでは
        // 「C++ 側だけ更新して build_managed.bat を忘れた」古い MyeScripting.dll を捕まえられない。
        // ★MYE_API_VERSION を上げたらここも同時に上げる (規則 11-e が機械照合する)
        internal const uint kExpectedApiVersion = 38u;

        public uint Version;
        public void* Engine;
        public delegate* unmanaged<void*, int, byte*, void> Log;
        public delegate* unmanaged<void*, byte, int> KeyDown;
        public delegate* unmanaged<void*, int, int> MouseButton;
        public delegate* unmanaged<void*, int*, int*, void> MousePos;
        public delegate* unmanaged<void*, byte*, MyeEntityId> CreateGameObject;
        public delegate* unmanaged<void*, MyeEntityId, void> DestroyGameObject;
        public delegate* unmanaged<void*, MyeEntityId, int> IsAlive;
        public delegate* unmanaged<void*, byte*, MyeEntityId> FindByName;
        public delegate* unmanaged<void*, MyeEntityId, MyeEntityId, void> SetParent;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3*, int> GetLocalPosition;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, int> SetLocalPosition;
        public delegate* unmanaged<void*, MyeEntityId, MyeQuat*, int> GetLocalRotation;
        public delegate* unmanaged<void*, MyeEntityId, MyeQuat, int> SetLocalRotation;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3*, int> GetLocalScale;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, int> SetLocalScale;
        public delegate* unmanaged<void*, float> RandomFloat01;
        public delegate* unmanaged<void*, float, float, float> RandomRange;
        public delegate* unmanaged<void*, MyeEntityId, byte*, int> AddComponentByName;
        public delegate* unmanaged<void*, MyeEntityId, byte*, byte*, int> SetMeshRenderer;
        // ---- gamepad / 物理 / オーディオ / シーン (v3) ----
        public delegate* unmanaged<void*, int> PadConnected;
        public delegate* unmanaged<void*, ushort, int> PadButton;
        public delegate* unmanaged<void*, MyeVec2*, MyeVec2*, void> PadSticks;
        public delegate* unmanaged<void*, float*, float*, void> PadTriggers;
        public delegate* unmanaged<void*, MyeVec3, MyeVec3, float, MyeRaycastHit*, int> Raycast;
        public delegate* unmanaged<void*, byte*, float, int> PlaySound;
        public delegate* unmanaged<void*, int, void> StopSound;
        public delegate* unmanaged<void*, byte*, void> LoadScene;
        // ---- 剛体操作 + 空間クエリ (v4、M28a) ----
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, int> AddForce;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, int> AddImpulse;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, int> AddTorque;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3*, int> GetVelocity;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, int> SetVelocity;
        public delegate* unmanaged<void*, MyeVec3, float, MyeEntityId*, int, int> OverlapSphere;
        public delegate* unmanaged<void*, MyeVec3, MyeVec3, MyeQuat, MyeEntityId*, int, int> OverlapBox;
        public delegate* unmanaged<void*, MyeVec3, MyeVec3, float, float, MyeRaycastHit*, int> SphereCast;
        // ---- キャラクターコントローラ + UI テキスト (v5、M29b) ----
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, int> CharacterMove;
        public delegate* unmanaged<void*, MyeEntityId, float, int> CharacterJump;
        public delegate* unmanaged<void*, MyeEntityId, int> CharacterIsGrounded;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3*, int> CharacterGetVelocity;
        public delegate* unmanaged<void*, MyeEntityId, byte*, int> SetTextMeshText;
        // ---- エフェクト制御 (v6、M32f) ----
        public delegate* unmanaged<void*, MyeEntityId, int, int> EmitterBurst;
        public delegate* unmanaged<void*, MyeEntityId, int, int> SetEmitterPlaying;
        public delegate* unmanaged<void*, MyeEntityId, int> RestartEffect;
        public delegate* unmanaged<void*, byte*, MyeVec3, MyeEntityId, void> PlayEffect;
        // ---- v7 (M37) ----
        public delegate* unmanaged<void*, byte*, MyeVec3, MyeEntityId, ulong> Instantiate;
        public delegate* unmanaged<void*, ulong, MyeEntityId> FindByFileId;
        public delegate* unmanaged<void*, MyeEntityId, int, int, int> SetAnimatorParam;
        public delegate* unmanaged<void*, MyeEntityId, int, int*, int> GetAnimatorParam;
        public delegate* unmanaged<void*, MyeEntityId, byte*, int> SetUIText;
        public delegate* unmanaged<void*, MyeEntityId, float, int> SetUIFill;
        public delegate* unmanaged<void*, MyeEntityId, MyeColor, int> SetUIColor;
        public delegate* unmanaged<void*, MyeEntityId, int, int> SetUIFocused;
        public delegate* unmanaged<void*, MyeEntityId, int, MyeEntityId> UIFocusNav;
        public delegate* unmanaged<void*, MyeVec3, MyeVec3, MyeColor, void> DebugDrawLine;
        public delegate* unmanaged<void*, MyeVec3, MyeVec3, float, uint, MyeRaycastHit*, int> RaycastMasked;
        public delegate* unmanaged<void*, MyeVec3, float, uint, MyeEntityId*, int, int> OverlapSphereMasked;
        public delegate* unmanaged<void*, MyeVec3, MyeVec3, float, float, uint, MyeRaycastHit*, int> SphereCastMasked;
        // ---- オーディオ (v8、M45)。**write-only** で、
        //      再生位置や再生中判定の読み取り API は意図的に存在しない (EngineAPI.h 参照) ----
        public delegate* unmanaged<void*, byte*, float, float, ulong> PlaySound2;
        public delegate* unmanaged<void*, byte*, MyeVec3, float, ulong> PlaySoundAt;
        public delegate* unmanaged<void*, ulong, float, void> StopVoice;
        public delegate* unmanaged<void*, ulong, float, void> SetVoiceVolume;
        public delegate* unmanaged<void*, ulong, float, void> SetVoicePitch;
        public delegate* unmanaged<void*, MyeEntityId, int> PlayAudioSource;
        public delegate* unmanaged<void*, MyeEntityId, float, int> StopAudioSource;
        public delegate* unmanaged<void*, byte*, float, void> SetBusVolume;
        public delegate* unmanaged<void*, byte*, float, int, void> PlayMusic;
        public delegate* unmanaged<void*, float, void> StopMusic;
        public delegate* unmanaged<void*, MyeEntityId, void> SetListenerEntity;
        // ---- 部位 (ソケット) クエリ (v9、M48h) ----
        public delegate* unmanaged<void*, MyeEntityId, byte*, MyeEntityId> FindPart;
        public delegate* unmanaged<void*, MyeEntityId, ulong, MyeEntityId*, int, int> FindPartsByTag;
        // ---- 部位ボリューム レイキャスト (v10、M49) ----
        public delegate* unmanaged<void*, MyeEntityId, ulong, MyeVec3, MyeVec3, float,
            MyeRaycastHit*, int> RaycastParts;
        // ---- 汎用フィールドアクセス (v11、M50d) ----
        public delegate* unmanaged<void*, MyeEntityId, ulong, ulong, void*, int, int*, int>
            GetComponentField;
        public delegate* unmanaged<void*, MyeEntityId, ulong, ulong, void*, int, int>
            SetComponentField;
        // ---- v12 (M51h): 入力アクション / UI 拡張 / ゲームフロー / パッド振動 ----
        public delegate* unmanaged<void*, int> GetMouseWheel;
        public delegate* unmanaged<void*, MyeEntityId, float, float, float, float, int> SetUIRect;
        public delegate* unmanaged<void*, MyeEntityId, int, int, int, int, int, int> SetUILayout;
        public delegate* unmanaged<void*, MyeEntityId, byte*, int> SetUITexture;
        public delegate* unmanaged<void*, float, float, MyeEntityId> UIHitTest;
        public delegate* unmanaged<void*, ulong, uint> GetActionState;
        public delegate* unmanaged<void*, ulong, float> GetAxisValue;
        public delegate* unmanaged<void*, int, int, void> SetTimeControl;
        public delegate* unmanaged<void*, int*, int*, void> GetTimeControl;
        public delegate* unmanaged<void*, ulong, void*, int, int> PersistSet;
        public delegate* unmanaged<void*, ulong, void*, int, int> PersistGet;
        public delegate* unmanaged<void*, int, void> SaveGame;
        public delegate* unmanaged<void*, int, void> LoadGame;
        public delegate* unmanaged<void*, float, float, void> SetPadVibration;
        // ---- v13 (M52i): ネット対戦の状態 + 入力アクションのレーン指定版 ----
        public delegate* unmanaged<void*, int> NetIsConnected;
        public delegate* unmanaged<void*, uint> NetLocalPlayer;
        public delegate* unmanaged<void*, uint> NetPlayerCount;
        public delegate* unmanaged<void*, float> NetPingMs;
        public delegate* unmanaged<void*, ulong> NetRollbackCount;
        public delegate* unmanaged<void*, ulong, uint, uint> GetActionForPlayer;
        public delegate* unmanaged<void*, ulong, uint, float> GetAxisForPlayer;
        // ---- v14 (M59k): 超リアル物理 (M59) の入口 8 本 ----
        public delegate* unmanaged<void*, MyeEntityId, byte*, int> RemoveComponentByName;
        public delegate* unmanaged<void*, MyeEntityId, byte*, int> HasComponentByName;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, MyeVec3, int> AddForceAtPosition;
        public delegate* unmanaged<void*, MyeEntityId, MyeEntityId, MyeContactInfo*, int>
            GetContactInfo;
        public delegate* unmanaged<void*, MyeVec3, MyeVec3*, int> SampleWind;
        public delegate* unmanaged<void*, float, float, float*, MyeVec3*, int> SampleTerrainHeight;
        public delegate* unmanaged<void*, MyeEntityId, int> WakeRigidbody;
        public delegate* unmanaged<void*, MyeEntityId, int> IsSleeping;
        // ---- v15 (M64a): マウスルック 2 本 ----
        public delegate* unmanaged<void*, int*, int*, void> GetMouseDelta;
        public delegate* unmanaged<void*, int, void> SetCursorMode;
        // ---- v16 (M70c): UI の対話 6 本 ----
        public delegate* unmanaged<void*, MyeEntityId, uint> UIButtonState;
        public delegate* unmanaged<void*, MyeEntityId> UIGetFocused;
        public delegate* unmanaged<void*, MyeEntityId, int> UISetFocused;
        public delegate* unmanaged<void*, float*, float*, void> MouseCanvasPos;
        public delegate* unmanaged<void*, MyeEntityId, MyeUIRect*, int> GetUIRect;
        public delegate* unmanaged<void*, int, int> LoadPersist;
        // ---- v17 (M71a): 現在のシーンの識別 ----
        // ★ラッパ (static class Engine) は**あえて足さない** — UISetFocused / LoadPersist と
        //   同じ理由で、C# レーンは record/verify 中に走らないため、C# が読んだシーン名を
        //   sim が読み返すとリプレイが壊れる
        public delegate* unmanaged<void*, byte*, int, int> GetSceneName;
        // ---- v18: 開発中の実行か ----
        // ★ラッパ (static class Engine) は足さない — C# 側に使い手がまだ無い。位置ミラーのために並べるだけ
        public delegate* unmanaged<void*, int> IsDevelopmentRun;
        // ---- v19: ウィンドウの表示モード ----
        // ★ラッパは足さない — C# 側に使い手がまだ無い。位置ミラーのために並べるだけ
        public delegate* unmanaged<void*, int, void> SetWindowMode;
        public delegate* unmanaged<void*, int> GetWindowMode;
        // ---- v20: 汎用タグ ----
        public delegate* unmanaged<void*, byte*, int> TagIndex;
        public delegate* unmanaged<void*, MyeEntityId, int, int> HasTag;
        public delegate* unmanaged<void*, MyeEntityId, int, int, int> SetTag;
        public delegate* unmanaged<void*, int, MyeEntityId*, int, int> FindEntitiesWithTag;
        // ---- v21 (M78e): Compute ABI ----
        public delegate* unmanaged<void*, uint, uint, uint, ulong> CreateComputeBuffer;
        public delegate* unmanaged<void*, ulong, void> ReleaseComputeBuffer;
        public delegate* unmanaged<void*, byte*, byte*, ulong, int> SetComputeBuffer;
        public delegate* unmanaged<void*, byte*, byte*, float, int> SetComputeFloat;
        public delegate* unmanaged<void*, byte*, byte*, float, float, float, float, int> SetComputeFloat4;
        public delegate* unmanaged<void*, byte*, byte*, ulong, int> SetComputeTextureFromAsset;
        public delegate* unmanaged<void*, byte*, uint, uint, uint, int> DispatchCompute;
        // ---- v22 (M80l): 破壊への損傷 ----
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, float, float, void> ApplyFractureDamage;
        // ---- v23 (M81f): 専用サーバのレーン状態と参加・離脱 ----
        // ★ラッパは足さない — C# レーンはネット中は止まるので使い手が無い。位置ミラーのために並べるだけ
        public delegate* unmanaged<void*, uint> NetLaneMask;
        public delegate* unmanaged<void*, uint, uint> NetLaneState;
        public delegate* unmanaged<void*, uint, ulong> NetLanePlayerId;
        public delegate* unmanaged<void*, uint> NetSystemEventCount;
        public delegate* unmanaged<void*, uint, MyeNetSystemEvent*, int> NetGetSystemEvent;
        // ---- v24 (M82i): NavMesh ----
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, int> NavSetDestination;
        public delegate* unmanaged<void*, MyeEntityId, int> NavStop;
        public delegate* unmanaged<void*, MyeEntityId, MyeNavAgentState*, int> NavGetAgentState;
        public delegate* unmanaged<void*, int, MyeVec3, MyeVec3, uint, MyeVec3*, int, int*, int> NavFindPath;
        public delegate* unmanaged<void*, int, MyeVec3, MyeVec3, uint, MyeVec3*, int> NavSamplePosition;
        public delegate* unmanaged<void*, int, MyeVec3, MyeVec3, uint, MyeNavRaycastHit*, int> NavRaycast;
        public delegate* unmanaged<void*, int, MyeVec3, float, uint, MyeVec3*, int> NavFindRandomPoint;
        public delegate* unmanaged<void*, MyeEntityId, int> NavCompleteLink;
        // ---- v25 (M83b): AI の知覚 ----
        public delegate* unmanaged<void*, MyeVec3, float, float, MyeEntityId, int> PerceptionReportNoise;
        public delegate* unmanaged<void*, MyeEntityId, MyeEntityId, float, MyeVec3, int> PerceptionReportDamage;
        public delegate* unmanaged<void*, MyeEntityId, int> PerceptionGetCount;
        public delegate* unmanaged<void*, MyeEntityId, int, MyePercept*, int> PerceptionGet;
        public delegate* unmanaged<void*, MyeEntityId, MyeEntityId, int> PerceptionCanSee;
        // ---- v26 (M84d2): NavMesh の続き ----
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, int> NavWarp;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, MyeNavPath*, int> NavCalculatePath;
        public delegate* unmanaged<void*, MyeEntityId, MyeNavPath*, int> NavSetPath;
        public delegate* unmanaged<void*, int, MyeVec3, MyeVec3, uint, ulong, MyeVec3*, int, int*, int> NavFindPathFiltered;
        public delegate* unmanaged<void*, int, MyeVec3, MyeVec3, uint, ulong, MyeVec3*, int> NavSamplePositionFiltered;
        public delegate* unmanaged<void*, int, MyeVec3, MyeVec3, uint, ulong, MyeNavRaycastHit*, int> NavRaycastFiltered;
        public delegate* unmanaged<void*, int, MyeVec3, float, uint, ulong, MyeVec3*, int> NavFindRandomPointFiltered;
        // ---- v27 (M85k): ビヘイビアツリー ----
        public delegate* unmanaged<void*, MyeEntityId, ulong, MyeBbValue*, int> BtGetBlackboard;
        public delegate* unmanaged<void*, MyeEntityId, ulong, MyeBbValue*, int> BtSetBlackboard;
        public delegate* unmanaged<void*, MyeEntityId, MyeEntityId, ulong, MyeBtEventPayload*, int> BtSendEvent;
        public delegate* unmanaged<void*, MyeEntityId, int> BtEventCount;
        public delegate* unmanaged<void*, MyeEntityId, int, MyeBtEvent*, int> BtGetEvent;
        public delegate* unmanaged<void*, MyeEntityId, ulong, int, int> AnimatorPlay;
        public delegate* unmanaged<void*, MyeEntityId, int> BtRestart;
        // ---- v28 (M89c): Animator の型付きパラメータとステート ----
        public delegate* unmanaged<void*, MyeEntityId, ulong, float, int> AnimatorSetFloat;
        public delegate* unmanaged<void*, MyeEntityId, ulong, int, int> AnimatorSetInt;
        public delegate* unmanaged<void*, MyeEntityId, ulong, int, int> AnimatorSetBool;
        public delegate* unmanaged<void*, MyeEntityId, ulong, int> AnimatorSetTrigger;
        public delegate* unmanaged<void*, MyeEntityId, ulong, MyeAnimatorParam*, int> AnimatorGetParam;
        public delegate* unmanaged<void*, MyeEntityId, MyeAnimatorState*, int> AnimatorGetState;
        // ---- v29 (M91e): Compute.ForEach ----
        public delegate* unmanaged<void*, MyeEntityId, uint, uint, uint, ulong> ComputeCreateBuffer;
        public delegate* unmanaged<void*, ulong, int> ComputeReleaseBuffer;
        public delegate* unmanaged<void*, ulong, void*, uint, int> ComputeWriteBuffer;
        public delegate* unmanaged<void*, ulong, void*, uint, int, int> ComputeReadBuffer;
        public delegate* unmanaged<void*, byte*, uint, void*, uint, ulong*, uint, byte*, ulong> ComputeForEach;
        public delegate* unmanaged<void*, ulong, int> ComputeJobStatus;
        public delegate* unmanaged<void*, ulong, int> ComputeJobTarget;
        public delegate* unmanaged<void*, ulong, int> ComputeJobWait;
        public delegate* unmanaged<void*, MyeKernelDesc*, uint, int> ComputeRegisterManagedKernels;
        public delegate* unmanaged<void*, MyeComputeDecl*, uint, int> ComputeSetManagedDeclarations;
        // ---- v30 (M93): オンラインのロビー (表示専用) ----
        public delegate* unmanaged<void*, uint> OnlineMemberCount;
        public delegate* unmanaged<void*, uint, byte*, uint, uint> OnlineMemberName;
        public delegate* unmanaged<void*, uint, uint> OnlineMemberFlags;
        public delegate* unmanaged<void*, byte*, uint, uint> OnlineJoinCode;
        // ---- v31 (M94n): 2D ----
        public delegate* unmanaged<void*, MyeVec3, MyeVec3, uint, MyeEntityId*, int, int> OverlapBoxMasked;
        public delegate* unmanaged<void*, MyeVec3, MyeVec3, MyeVec3, float, uint, MyeRaycastHit*, int> BoxCast;
        public delegate* unmanaged<void*, byte*, byte*, ulong> SpriteByName;
        public delegate* unmanaged<void*, MyeEntityId, int, int, int, uint> TilemapGetCell;
        public delegate* unmanaged<void*, MyeEntityId, int, int, int, uint, int> TilemapSetCell;
        public delegate* unmanaged<void*, MyeEntityId, int, int, int, int, int, uint, int> TilemapFillRect;
        public delegate* unmanaged<void*, MyeEntityId, int, int, int, int, int> TilemapDamageCell;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, int*, int*, int> TilemapWorldToCell;
        public delegate* unmanaged<void*, MyeEntityId, int, int, MyeVec3*, int> TilemapCellToWorld;
        public delegate* unmanaged<void*, MyeEntityId, int, int*, int*, int*, int*, int> TilemapGetBounds;
        // ---- v32 (M95): アクション戦闘 ----
        public delegate* unmanaged<void*, MyeEntityId, int, int> AnimatorSetPause;
        public delegate* unmanaged<void*, MyeEntityId, int> AnimatorGetPause;
        public delegate* unmanaged<void*, MyeEntityId, ulong, MyeVec3, float, MyeEntityId*, int, int> OverlapSphereParts;
        public delegate* unmanaged<void*, MyeEntityId, ulong, MyeVec3, MyeVec3, float, float, MyeRaycastHit*, int> SphereCastParts;
        public delegate* unmanaged<void*, MyeEntityId, ulong, MyeVec3, MyeVec3, float, MyeEntityId*, int, int> OverlapCapsuleParts;
        // v33 (M93e): スクリプト間メッセージ。C# レーンからの呼び出しはエンジン側が 0 を返す (NoHash レーンは hash 側へ書かない)。
        // 受信は ManagedVTable.InvokeMessage → MyeScript.OnMessage
        public delegate* unmanaged<void*, MyeEntityId, MyeEntityId, ulong, int, int> SendScriptMessage;
        // v31 (M94h): 手触り。PlayFeel / PlayFeelDesc / StopFeel / ConsumeAction は C# レーンからは失敗する
        // (hash 対象の状態を NoHash レーンから動かさない、v30 と同じ規則)。IsSimStepping と SetFeelOutputScale は使える
        public delegate* unmanaged<void*, ulong, float, int> PlayFeel;
        public delegate* unmanaged<void*, void*, float, int> PlayFeelDesc;
        public delegate* unmanaged<void*, int, void> StopFeel;
        public delegate* unmanaged<void*, ulong, uint, int> ConsumeAction;
        public delegate* unmanaged<void*, int> IsSimStepping;
        public delegate* unmanaged<void*, uint, float, void> SetFeelOutputScale;
        // v35 (M96d): かき乱しフィールド。FieldAddImpulse は C# レーンからは常に 0 (hash 対象の状態を NoHash レーンから動かさない)。
        // FieldSample は読み取りなので使える
        public delegate* unmanaged<void*, MyeFieldImpulse*, int> FieldAddImpulse;
        public delegate* unmanaged<void*, MyeEntityId, MyeVec3, MyeFieldSample*, int> FieldSample;
        // v36 (M101): レーン別マウス
        public delegate* unmanaged<void*, uint, int*, int*, void> GetMouseDeltaFor;
        public delegate* unmanaged<void*, MyeEntityId, byte*, byte*, float, int> SetCameraFxFloat;
        public delegate* unmanaged<void*, MyeEntityId, byte*, byte*, MyeVec4, int> SetCameraFxVector;
        public delegate* unmanaged<void*, MyeEntityId, byte*, byte*, int> ClearCameraFxProperty;
        public delegate* unmanaged<void*, MyeEntityId, byte*, int> ClearCameraFxPass;
        public delegate* unmanaged<void*, MyeEntityId, int> ClearCameraFxOverrides;
        public delegate* unmanaged<void*, MyeEntityId, byte*, int> WasCameraFxPassDrawn;
        // v38 (M111n): InputField。GetInputText / UIEditingInput は読み取りなので C# から使える。
        // SetInputText は C# レーンからは常に 0 (本文はハッシュ対象 = NoHash レーンから動かさない) — 位置のためだけに載せる
        public delegate* unmanaged<void*, MyeEntityId, byte*, int, int> GetInputText;
        public delegate* unmanaged<void*, MyeEntityId, byte*, int> SetInputText;
        public delegate* unmanaged<void*, MyeEntityId> UIEditingInput;
    }

    // ネイティブ ManagedHost が保持する関数ポインタ表。Bootstrap がここに書き込む。
    // ネイティブ側 MyeManagedVTable (ManagedHost.h) とフィールド順を一致させること。
    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct ManagedVTable
    {
        public delegate* unmanaged<byte*, int> Compile;
        public delegate* unmanaged<int> GetTypeCount;
        public delegate* unmanaged<int, byte*, int, int> GetTypeName;
        public delegate* unmanaged<int, int> GetFieldCount;
        public delegate* unmanaged<int, int, byte*, int, int*, int> GetFieldInfo;
        public delegate* unmanaged<int, MyeEntityId, int> CreateInstance;
        public delegate* unmanaged<int, void> DestroyInstance;
        public delegate* unmanaged<int, int, float, ulong, void> Invoke;
        public delegate* unmanaged<int, MyeEntityId, int, void> InvokeTrigger;
        public delegate* unmanaged<int, int, byte*, int, int> GetFieldValue;
        public delegate* unmanaged<int, int, byte*, int, int> SetFieldValue;
        public delegate* unmanaged<int, byte*, int, int> Serialize;
        public delegate* unmanaged<int, byte*, void> Deserialize;
        public delegate* unmanaged<void> ResetInstances;
        // M28c 末尾追加 (ManagedHost.h の MyeManagedVTable と同順)。kind: 0=enter 1=stay 2=exit
        public delegate* unmanaged<int, MyeEntityId, int, MyeVec3, void> InvokeCollision;
        // v22 (M80l) 末尾追加。piece = 分かれた塊のリーダー、point/impulse は荷重最大の破片
        public delegate* unmanaged<int, MyeEntityId, MyeVec3, float, void> InvokeBreak;
        // v27 (M85l) 末尾追加。BT の C# タスク 1 手 (phase: 0=enter 1=tick 2=abort)。
        // 戻り値: 0=Running 1=Success 2=Failure、-1=その名前のクラスが無い
        // 6 つ目の引数 = インスタンスを作った直後に書くフィールドの JSON (空文字 = なし)
        public delegate* unmanaged<MyeEntityId, int, byte*, int, ulong, byte*, int> BtTask;
        // [BtTask] クラスの一覧 (JSON UTF-8)。buf に収まる分だけ書き (終端の NUL 込み)、全体のバイト数 (NUL を含まない) を返す (bufLen = 0 で長さだけ)
        public delegate* unmanaged<byte*, int, int> BtTaskCatalog;
        // v33 (M93e) 末尾追加。スクリプト間メッセージの受信 (from, nameHash, value)
        public delegate* unmanaged<int, MyeEntityId, ulong, int, void> InvokeMessage;
    }

    // native → managed の起動引数 (ManagedHost.cpp の MyeBootstrapArgs と一致)
    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct BootstrapArgs
    {
        public MyeEngineApi* Api;
        public ManagedVTable* OutVtable;
        // M93a: managed 側が自分の kExpectedApiVersion を書き戻す (ネイティブが不一致のログに両方の版を出すため)。
        // 旧 MyeScripting.dll はこの欄を知らない = 0 のまま。argLength で欄の有無を確かめてから書く
        public uint ManagedApiVersion;
    }

    // MyeEngineApi をラップして C# から呼びやすくする静的窓口。
    // ネイティブが所有する api テーブルへのポインタを保持する (engine コンテキストは毎 tick 更新される)。
    internal static unsafe class Engine
    {
        private static MyeEngineApi* _api;

        public static bool Ready => _api != null;

        public static void Init(MyeEngineApi* api) { _api = api; }

        // UTF-8 (null 終端) にして固定領域から呼ぶための一時バッファヘルパ
        private static byte[] Utf8(string s)
        {
            int n = Encoding.UTF8.GetByteCount(s);
            var b = new byte[n + 1];
            Encoding.UTF8.GetBytes(s, 0, s.Length, b, 0);
            b[n] = 0;
            return b;
        }

        public static void Log(string message, int level = 1)
        {
            if (_api == null) return;
            var b = Utf8(message);
            fixed (byte* p = b) { _api->Log(_api->Engine, level, p); }
        }

        public static bool KeyDown(byte vk) => _api != null && _api->KeyDown(_api->Engine, vk) != 0;
        public static bool MouseButton(int button) => _api != null && _api->MouseButton(_api->Engine, button) != 0;

        public static void MousePos(out int x, out int y)
        {
            x = 0; y = 0;
            if (_api == null) return;
            fixed (int* px = &x) fixed (int* py = &y) { _api->MousePos(_api->Engine, px, py); }
        }

        public static float RandomFloat01() => _api != null ? _api->RandomFloat01(_api->Engine) : 0.0f;
        public static float RandomRange(float lo, float hi) => _api != null ? _api->RandomRange(_api->Engine, lo, hi) : lo;

        public static MyeEntityId CreateGameObject(string name)
        {
            if (_api == null) return MyeEntityId.Null;
            var b = Utf8(name);
            fixed (byte* p = b) { return _api->CreateGameObject(_api->Engine, p); }
        }

        public static void DestroyGameObject(MyeEntityId id) { if (_api != null) _api->DestroyGameObject(_api->Engine, id); }
        public static bool IsAlive(MyeEntityId id) => _api != null && _api->IsAlive(_api->Engine, id) != 0;

        public static MyeEntityId FindByName(string name)
        {
            if (_api == null) return MyeEntityId.Null;
            var b = Utf8(name);
            fixed (byte* p = b) { return _api->FindByName(_api->Engine, p); }
        }

        public static void SetParent(MyeEntityId child, MyeEntityId parent) { if (_api != null) _api->SetParent(_api->Engine, child, parent); }

        public static MyeVec3 GetLocalPosition(MyeEntityId id)
        {
            MyeVec3 v = default;
            if (_api != null) _api->GetLocalPosition(_api->Engine, id, &v);
            return v;
        }
        public static void SetLocalPosition(MyeEntityId id, MyeVec3 v) { if (_api != null) _api->SetLocalPosition(_api->Engine, id, v); }

        public static MyeQuat GetLocalRotation(MyeEntityId id)
        {
            MyeQuat q = MyeQuat.Identity;
            if (_api != null) _api->GetLocalRotation(_api->Engine, id, &q);
            return q;
        }
        public static void SetLocalRotation(MyeEntityId id, MyeQuat q) { if (_api != null) _api->SetLocalRotation(_api->Engine, id, q); }

        public static MyeVec3 GetLocalScale(MyeEntityId id)
        {
            MyeVec3 v = MyeVec3.One;
            if (_api != null) _api->GetLocalScale(_api->Engine, id, &v);
            return v;
        }
        public static void SetLocalScale(MyeEntityId id, MyeVec3 v) { if (_api != null) _api->SetLocalScale(_api->Engine, id, v); }

        public static bool AddComponent(MyeEntityId id, string name)
        {
            if (_api == null) return false;
            var b = Utf8(name);
            fixed (byte* p = b) { return _api->AddComponentByName(_api->Engine, id, p) != 0; }
        }

        public static bool SetMeshRenderer(MyeEntityId id, string meshKey, string materialKey)
        {
            if (_api == null) return false;
            var mb = Utf8(meshKey);
            var cb = Utf8(materialKey);
            fixed (byte* mp = mb) fixed (byte* cp = cb) { return _api->SetMeshRenderer(_api->Engine, id, mp, cp) != 0; }
        }

        // ---- 剛体操作 (v4、M28a) ----
        public static bool AddForce(MyeEntityId id, MyeVec3 force)
            => _api != null && _api->AddForce(_api->Engine, id, force) != 0;
        public static bool AddImpulse(MyeEntityId id, MyeVec3 impulse)
            => _api != null && _api->AddImpulse(_api->Engine, id, impulse) != 0;
        public static bool AddTorque(MyeEntityId id, MyeVec3 torque)
            => _api != null && _api->AddTorque(_api->Engine, id, torque) != 0;

        public static MyeVec3 GetVelocity(MyeEntityId id)
        {
            MyeVec3 v = default;
            if (_api != null) _api->GetVelocity(_api->Engine, id, &v);
            return v;
        }
        public static bool SetVelocity(MyeEntityId id, MyeVec3 v)
            => _api != null && _api->SetVelocity(_api->Engine, id, v) != 0;

        // ---- キャラクターコントローラ (v5、M29b) ----
        public static bool CharacterMove(MyeEntityId id, MyeVec3 move)
            => _api != null && _api->CharacterMove(_api->Engine, id, move) != 0;
        public static bool CharacterJump(MyeEntityId id, float speed)
            => _api != null && _api->CharacterJump(_api->Engine, id, speed) != 0;
        public static bool CharacterIsGrounded(MyeEntityId id)
            => _api != null && _api->CharacterIsGrounded(_api->Engine, id) != 0;
        public static MyeVec3 CharacterGetVelocity(MyeEntityId id)
        {
            MyeVec3 v = default;
            if (_api != null) _api->CharacterGetVelocity(_api->Engine, id, &v);
            return v;
        }

        // ---- UI テキスト (v5 で予約、M29c の TextMesh で実装) ----
        public static bool SetTextMeshText(MyeEntityId id, string text)
        {
            if (_api == null) return false;
            var b = Utf8(text ?? "");
            fixed (byte* p = b) { return _api->SetTextMeshText(_api->Engine, id, p) != 0; }
        }

        // ---- エフェクト制御 (v6、M32f) ----
        public static bool EmitterBurst(MyeEntityId id, int count)
            => _api != null && _api->EmitterBurst(_api->Engine, id, count) != 0;
        public static bool SetEmitterPlaying(MyeEntityId id, bool playing)
            => _api != null && _api->SetEmitterPlaying(_api->Engine, id, playing ? 1 : 0) != 0;
        public static bool RestartEffect(MyeEntityId id)
            => _api != null && _api->RestartEffect(_api->Engine, id) != 0;
        public static void PlayEffect(string prefabKey, MyeVec3 pos, MyeEntityId parent = default)
        {
            if (_api == null) return;
            var b = Utf8(prefabKey ?? "");
            fixed (byte* p = b) { _api->PlayEffect(_api->Engine, p, pos, parent); }
        }

        // ---- 空間クエリ ----
        public static bool Raycast(MyeVec3 origin, MyeVec3 dir, float maxDist, out MyeRaycastHit hit)
        {
            hit = default;
            if (_api == null) return false;
            fixed (MyeRaycastHit* p = &hit) { return _api->Raycast(_api->Engine, origin, dir, maxDist, p) != 0; }
        }

        // ---- v7 (M37) ----
        // Instantiate: 生成は tick 末。戻り値 = 予約されたルート fileId (0 = 失敗)。
        // 次 tick 以降に FindByFileId で EntityID に解決する
        public static ulong Instantiate(string prefabKey, MyeVec3 pos, MyeEntityId parent = default)
        {
            if (_api == null) return 0;
            var b = Utf8(prefabKey ?? "");
            fixed (byte* p = b) { return _api->Instantiate(_api->Engine, p, pos, parent); }
        }
        public static MyeEntityId FindByFileId(ulong fileId)
            => _api != null ? _api->FindByFileId(_api->Engine, fileId) : default;

        public static bool SetAnimatorParam(MyeEntityId id, int index, int value)
            => _api != null && _api->SetAnimatorParam(_api->Engine, id, index, value) != 0;
        public static int GetAnimatorParam(MyeEntityId id, int index)
        {
            int v = 0;
            if (_api != null) _api->GetAnimatorParam(_api->Engine, id, index, &v);
            return v;
        }

        public static bool SetUIText(MyeEntityId id, string text)
        {
            if (_api == null) return false;
            var b = Utf8(text ?? "");
            fixed (byte* p = b) { return _api->SetUIText(_api->Engine, id, p) != 0; }
        }
        public static bool SetUIFill(MyeEntityId id, float amount)
            => _api != null && _api->SetUIFill(_api->Engine, id, amount) != 0;
        public static bool SetUIColor(MyeEntityId id, MyeColor color)
            => _api != null && _api->SetUIColor(_api->Engine, id, color) != 0;
        public static bool SetUIFocused(MyeEntityId id, bool focused)
            => _api != null && _api->SetUIFocused(_api->Engine, id, focused ? 1 : 0) != 0;
        // dir: 0=上 1=下 2=左 3=右。候補が無ければ current をそのまま返す
        public static MyeEntityId UIFocusNav(MyeEntityId current, int dir)
            => _api != null ? _api->UIFocusNav(_api->Engine, current, dir) : current;

        public static void DebugDrawLine(MyeVec3 a, MyeVec3 b, MyeColor color)
        {
            if (_api != null) _api->DebugDrawLine(_api->Engine, a, b, color);
        }

        public static bool RaycastMasked(MyeVec3 origin, MyeVec3 dir, float maxDist, uint mask,
                                         out MyeRaycastHit hit)
        {
            hit = default;
            if (_api == null) return false;
            fixed (MyeRaycastHit* p = &hit)
            {
                return _api->RaycastMasked(_api->Engine, origin, dir, maxDist, mask, p) != 0;
            }
        }
        public static int OverlapSphereMasked(MyeVec3 center, float radius, uint mask,
                                              MyeEntityId[] outEntities)
        {
            if (_api == null) return 0;
            fixed (MyeEntityId* p = outEntities)
            {
                return _api->OverlapSphereMasked(_api->Engine, center, radius, mask, p,
                                                 outEntities?.Length ?? 0);
            }
        }
        public static bool SphereCastMasked(MyeVec3 origin, MyeVec3 dir, float radius,
                                            float maxDist, uint mask, out MyeRaycastHit hit)
        {
            hit = default;
            if (_api == null) return false;
            fixed (MyeRaycastHit* p = &hit)
            {
                return _api->SphereCastMasked(_api->Engine, origin, dir, radius, maxDist, mask, p)
                       != 0;
            }
        }

        // ---- オーディオ (v8、M45g) ----
        // ★**write-only**。再生位置・再生中判定・バス音量の取得 API は存在せず、今後も追加しない
        //   (実時間で動くオーディオを sim が読むとリプレイが壊れるため。EngineAPI.h 参照)。
        //
        // soundKey は .sound.json の名前 (= ファイル名から ".sound" を除いた stem) が第一候補で、
        // 見つからなければ素の .wav / .ogg のファイル名 stem で引かれる。
        // 戻り値のハンドルは呼出時に予約される単調増加値で、リプレイでも同じ値になる (0 = 失敗)

        public static ulong PlaySound(string soundKey, float volume = 1.0f, float pitch = 1.0f)
        {
            if (_api == null) return 0;
            var b = Utf8(soundKey ?? "");
            fixed (byte* p = b) { return _api->PlaySound2(_api->Engine, p, volume, pitch); }
        }
        // ワールド座標で鳴らす。2D 設定の音でも 3D に載る (座標を渡した以上は定位させる)
        public static ulong PlaySoundAt(string soundKey, MyeVec3 worldPos, float volume = 1.0f)
        {
            if (_api == null) return 0;
            var b = Utf8(soundKey ?? "");
            fixed (byte* p = b) { return _api->PlaySoundAt(_api->Engine, p, worldPos, volume); }
        }
        // fadeSeconds > 0 で音量を落としてから止める。鳴り終わったハンドルへの指定は無視される
        public static void StopVoice(ulong handle, float fadeSeconds = 0.0f)
        {
            if (_api != null) _api->StopVoice(_api->Engine, handle, fadeSeconds);
        }
        public static void SetVoiceVolume(ulong handle, float volume)
        {
            if (_api != null) _api->SetVoiceVolume(_api->Engine, handle, volume);
        }
        public static void SetVoicePitch(ulong handle, float pitch)
        {
            if (_api != null) _api->SetVoicePitch(_api->Engine, handle, pitch);
        }
        // AudioSource コンポーネントを持つエンティティの再生 / 停止。非所持なら false
        public static bool PlayAudioSource(MyeEntityId id)
            => _api != null && _api->PlayAudioSource(_api->Engine, id) != 0;
        public static bool StopAudioSource(MyeEntityId id, float fadeSeconds = 0.0f)
            => _api != null && _api->StopAudioSource(_api->Engine, id, fadeSeconds) != 0;
        // busName は "Master" / "BGM" / "SE" / "UI" 等 (.mixer.json のバス名。大文字小文字無視)
        public static void SetBusVolume(string busName, float volume)
        {
            if (_api == null) return;
            var b = Utf8(busName ?? "");
            fixed (byte* p = b) { _api->SetBusVolume(_api->Engine, p, volume); }
        }
        // BGM。同じ曲を再指定しても頭出しし直さない (シーンを跨いで鳴り続ける)
        public static void PlayMusic(string soundKey, float fadeSeconds = 1.0f, bool loop = true)
        {
            if (_api == null) return;
            var b = Utf8(soundKey ?? "");
            fixed (byte* p = b) { _api->PlayMusic(_api->Engine, p, fadeSeconds, loop ? 1 : 0); }
        }
        public static void StopMusic(float fadeSeconds = 1.0f)
        {
            if (_api != null) _api->StopMusic(_api->Engine, fadeSeconds);
        }
        // 3D リスナーを固定する。default (null id) で自動 (AudioListener → primary カメラ) に戻る
        public static void SetListenerEntity(MyeEntityId id)
        {
            if (_api != null) _api->SetListenerEntity(_api->Engine, id);
        }

        // ---- 部位 (ソケット) (v9、M48h) ----
        // 「アセットが公開した取り付け位置」を名前パス / タグで引く。取り付けは SetParent。
        // ★C# レーンはリプレイ/ワールドハッシュの対象外 (別レーン) — 引く行為自体は
        //   決定論だが、C# から sim を動かす経路は record/verify で回らないので注意

        // タグ名 → タグ ID。FNV-1a 64bit で、ネイティブ Engine/Core/Util/Hash.h の HashStr と
        // 同一の定数 (バイト列は UTF-8)。ここがズレると同じ名前で別 ID を引くことになる
        public static ulong PartTag(string name)
        {
            if (string.IsNullOrEmpty(name)) return 0ul;
            ulong h = 14695981039346656037ul;
            foreach (byte b in Encoding.UTF8.GetBytes(name))
            {
                h ^= b;
                h *= 1099511628211ul;
            }
            return h;
        }

        // root から '/' 区切りの名前パスで降下する ("Hips/LegL")。空パスは root 自身。
        // 見つからなければ MyeEntityId.Null
        public static MyeEntityId FindPart(MyeEntityId root, string path)
        {
            if (_api == null) return MyeEntityId.Null;
            var b = Utf8(path ?? "");
            fixed (byte* p = b) { return _api->FindPart(_api->Engine, root, p); }
        }

        // タグ一致の部位を DFS 順に outParts へ書く。戻り値は **切り捨て前の総ヒット数**
        // (戻り値 > outParts.Length ならバッファが足りていない)
        public static int FindPartsByTag(MyeEntityId root, string tagName, MyeEntityId[] outParts)
        {
            if (_api == null) return 0;
            fixed (MyeEntityId* p = outParts)
            {
                return _api->FindPartsByTag(_api->Engine, root, PartTag(tagName), p,
                                            outParts?.Length ?? 0);
            }
        }

        // ---- 汎用タグ (v20) ----
        // 名前 → 番号 (未登録は -1)。毎フレーム引かず Start で解決して持つと安い
        public static int TagIndex(string name)
        {
            if (_api == null) return -1;
            var b = Utf8(name ?? "");
            fixed (byte* p = b) { return _api->TagIndex(_api->Engine, p); }
        }

        // 自分で持つタグだけを見る (祖先は見ない)
        public static bool HasTag(MyeEntityId id, int tagIndex)
            => _api != null && _api->HasTag(_api->Engine, id, tagIndex) != 0;

        public static bool SetTag(MyeEntityId id, int tagIndex, bool on)
            => _api != null && _api->SetTag(_api->Engine, id, tagIndex, on ? 1 : 0) != 0;

        // index 昇順で outIds へ書く。戻り値は **切り捨て前の総数**
        public static int FindEntitiesWithTag(int tagIndex, MyeEntityId[] outIds)
        {
            if (_api == null) return 0;
            fixed (MyeEntityId* p = outIds)
            {
                return _api->FindEntitiesWithTag(_api->Engine, tagIndex, p, outIds?.Length ?? 0);
            }
        }

        // 部位ボリューム (Part + PartBounds) へのレイキャスト (v10、M49)。
        // root = Null でシーン全体、tagName null/空で全部位。dir は正規化済みであること
        public static bool RaycastParts(MyeEntityId root, string tagName, MyeVec3 origin,
                                        MyeVec3 dir, float maxDist, out MyeRaycastHit hit)
        {
            hit = default;
            if (_api == null) return false;
            fixed (MyeRaycastHit* p = &hit)
            {
                return _api->RaycastParts(_api->Engine, root, PartTag(tagName), origin, dir,
                                          maxDist, p) != 0;
            }
        }

        // 部位への球の重なり (v32、M95)。index 昇順で outIds へ書き、戻り値は切り捨て前の総数。
        // root = Null でシーン全体、tagName null/空で全部位。outIds が null / 空なら数えるだけ
        public static int OverlapSphereParts(MyeEntityId root, string tagName, MyeVec3 center,
                                             float radius, MyeEntityId[] outIds)
        {
            if (_api == null) return 0;
            fixed (MyeEntityId* p = outIds)
            {
                return _api->OverlapSphereParts(_api->Engine, root, PartTag(tagName), center, radius,
                                                p, outIds?.Length ?? 0);
            }
        }

        // 部位への球の掃引 (v32、M95)。dir は正規化済みであること
        public static bool SphereCastParts(MyeEntityId root, string tagName, MyeVec3 origin,
                                           MyeVec3 dir, float radius, float maxDist,
                                           out MyeRaycastHit hit)
        {
            hit = default;
            if (_api == null) return false;
            fixed (MyeRaycastHit* p = &hit)
            {
                return _api->SphereCastParts(_api->Engine, root, PartTag(tagName), origin, dir,
                                             radius, maxDist, p) != 0;
            }
        }

        // 部位へのカプセル (両端点 p0 / p1 と半径) の重なり (v32、M95)。規約は OverlapSphereParts と同じ
        public static int OverlapCapsuleParts(MyeEntityId root, string tagName, MyeVec3 p0,
                                              MyeVec3 p1, float radius, MyeEntityId[] outIds)
        {
            if (_api == null) return 0;
            fixed (MyeEntityId* p = outIds)
            {
                return _api->OverlapCapsuleParts(_api->Engine, root, PartTag(tagName), p0, p1,
                                                 radius, p, outIds?.Length ?? 0);
            }
        }

        // ---- 汎用フィールドアクセス (v11、M50d) ----
        // comp/field は名前の FNV-1a 64bit (スキーマ codegen の生成定数を使う)。値コピーのみ。
        // C# スクリプト状態 (NoHash = 非決定論レーン) はエンジン側で遮断され失敗する。
        // Shared/ScriptTypes.h の MyeFieldType と同値 (文字列判定に使う分だけ)
        private const int FieldTypeString64 = 12;
        private const int FieldTypeString256 = 14;

        public static bool TryGetField<T>(MyeEntityId id, ulong compHash, ulong fieldHash,
                                          out T value) where T : unmanaged
        {
            value = default;
            if (_api == null) return false;
            T v = default;
            int type;
            int got = _api->GetComponentField(_api->Engine, id, compHash, fieldHash, &v,
                                              sizeof(T), &type);
            if (got != sizeof(T)) return false; // サイズ不一致 = 型違い (エンジン側でも拒否)
            value = v;
            return true;
        }

        public static bool SetField<T>(MyeEntityId id, ulong compHash, ulong fieldHash, T value)
            where T : unmanaged
        {
            if (_api == null) return false;
            return _api->SetComponentField(_api->Engine, id, compHash, fieldHash, &value,
                                           sizeof(T)) != 0;
        }

        // 文字列 (String64/256)。Get は終端までを UTF-8 で復元、Set はエンジン側が
        // 尾部ゼロ埋め + 終端を保証する (String64 ハッシュ罠対策)
        public static bool TryGetFieldString(MyeEntityId id, ulong compHash, ulong fieldHash,
                                             out string value)
        {
            value = null;
            if (_api == null) return false;
            var buf = new byte[256]; // String64/256 の両方を受ける (実サイズは戻り値)
            int type;
            int got;
            fixed (byte* p = buf)
            {
                got = _api->GetComponentField(_api->Engine, id, compHash, fieldHash, p,
                                              buf.Length, &type);
            }
            if (got <= 0 || (type != FieldTypeString64 && type != FieldTypeString256))
                return false;
            int n = 0;
            while (n < got && buf[n] != 0) n++;
            value = Encoding.UTF8.GetString(buf, 0, n);
            return true;
        }

        public static bool SetFieldString(MyeEntityId id, ulong compHash, ulong fieldHash,
                                          string value)
        {
            if (_api == null) return false;
            var b = Utf8(value ?? "");
            fixed (byte* p = b)
            {
                return _api->SetComponentField(_api->Engine, id, compHash, fieldHash, p,
                                               b.Length) != 0;
            }
        }

        // ---- v3 の回収 (M51h): LoadScene / gamepad ----
        // LoadScene は tick 末に遅延ロードされる (パスは assets 相対)
        public static void LoadScene(string scenePath)
        {
            if (_api == null) return;
            var b = Utf8(scenePath ?? "");
            fixed (byte* p = b) { _api->LoadScene(_api->Engine, p); }
        }
        public static bool PadConnected() => _api != null && _api->PadConnected(_api->Engine) != 0;
        public static bool PadButton(ushort buttonMask)
            => _api != null && _api->PadButton(_api->Engine, buttonMask) != 0;
        public static void PadSticks(out MyeVec2 left, out MyeVec2 right)
        {
            left = default; right = default;
            if (_api == null) return;
            fixed (MyeVec2* pl = &left) fixed (MyeVec2* pr = &right)
            {
                _api->PadSticks(_api->Engine, pl, pr);
            }
        }
        public static void PadTriggers(out float left, out float right)
        {
            left = 0; right = 0;
            if (_api == null) return;
            fixed (float* pl = &left) fixed (float* pr = &right)
            {
                _api->PadTriggers(_api->Engine, pl, pr);
            }
        }

        // ---- v4 の回収 (M51h): 無印 Overlap / SphereCast (マスク無し全レイヤー版) ----
        public static int OverlapSphere(MyeVec3 center, float radius, MyeEntityId[] outEntities)
        {
            if (_api == null) return 0;
            fixed (MyeEntityId* p = outEntities)
            {
                return _api->OverlapSphere(_api->Engine, center, radius, p,
                                           outEntities?.Length ?? 0);
            }
        }
        public static int OverlapBox(MyeVec3 center, MyeVec3 halfExtents, MyeQuat rotation,
                                     MyeEntityId[] outEntities)
        {
            if (_api == null) return 0;
            fixed (MyeEntityId* p = outEntities)
            {
                return _api->OverlapBox(_api->Engine, center, halfExtents, rotation, p,
                                        outEntities?.Length ?? 0);
            }
        }
        public static bool SphereCast(MyeVec3 origin, MyeVec3 dir, float radius, float maxDist,
                                      out MyeRaycastHit hit)
        {
            hit = default;
            if (_api == null) return false;
            fixed (MyeRaycastHit* p = &hit)
            {
                return _api->SphereCast(_api->Engine, origin, dir, radius, maxDist, p) != 0;
            }
        }

        // ---- v12 (M51h): 入力アクション / UI 拡張 / ゲームフロー / パッド振動 ----
        // 名前 → FNV-1a 64bit (ネイティブ HashStr と同一定数。PartTag と同じ実装)
        public static ulong NameHash(string name) => PartTag(name);

        public static int GetMouseWheel()
            => _api != null ? _api->GetMouseWheel(_api->Engine) : 0;

        // アクションマップ (assets/input/actions.json)。bit0=held 1=pressed 2=released
        public static uint GetActionState(string name)
            => _api != null ? _api->GetActionState(_api->Engine, NameHash(name)) : 0u;
        public static float GetAxisValue(string name)
            => _api != null ? _api->GetAxisValue(_api->Engine, NameHash(name)) : 0.0f;

        // UI 書込 (UIElement は描画レーン。読めるのは下の GetUIRect の解決済み矩形だけ)。
        // w/h・anchor 以降の負値は「現値維持」
        public static bool SetUIRect(MyeEntityId id, float x, float y, float w = -1.0f,
                                     float h = -1.0f)
            => _api != null && _api->SetUIRect(_api->Engine, id, x, y, w, h) != 0;
        public static bool SetUILayout(MyeEntityId id, int anchor, int space = -1,
                                       int clipChildren = -1, int align = -1, int wrap = -1)
            => _api != null
               && _api->SetUILayout(_api->Engine, id, anchor, space, clipChildren, align, wrap)
                  != 0;
        public static bool SetUITexture(MyeEntityId id, string textureKey)
        {
            if (_api == null) return false;
            var b = Utf8(textureKey ?? "");
            fixed (byte* p = b) { return _api->SetUITexture(_api->Engine, id, p) != 0; }
        }
        // 基準解像度 (1920x1080) でのヒットテスト。無ヒットは MyeEntityId.Null
        public static MyeEntityId UIHitTest(float x, float y)
            => _api != null ? _api->UIHitTest(_api->Engine, x, y) : MyeEntityId.Null;

        // ゲームフロー (M51g)。ポーズ中もスクリプト (C#/C++) は走り続ける
        public static void SetTimeControl(bool paused, int scalePercent)
        {
            if (_api != null) _api->SetTimeControl(_api->Engine, paused ? 1 : 0, scalePercent);
        }
        public static void GetTimeControl(out bool paused, out int scalePercent)
        {
            int p = 0, s = 100;
            if (_api != null) _api->GetTimeControl(_api->Engine, &p, &s);
            paused = p != 0;
            scalePercent = s;
        }

        // PersistStore (シーン跨ぎ永続)。値は unmanaged 型のバイトコピー
        public static bool PersistSet<T>(string key, T value) where T : unmanaged
            => _api != null
               && _api->PersistSet(_api->Engine, NameHash(key), &value, sizeof(T)) != 0;
        public static bool TryPersistGet<T>(string key, out T value) where T : unmanaged
        {
            value = default;
            if (_api == null) return false;
            T v = default;
            // 戻り値は実バイト数 (-1 = 不在)。サイズ厳密一致で読めたときだけ採用 (型違い防止)
            if (_api->PersistGet(_api->Engine, NameHash(key), &v, sizeof(T)) != sizeof(T))
                return false;
            value = v;
            return true;
        }

        public static void SaveGame(int slot) { if (_api != null) _api->SaveGame(_api->Engine, slot); }
        public static void LoadGame(int slot) { if (_api != null) _api->LoadGame(_api->Engine, slot); }

        // パッド振動 (出力レーン、0..1)。record/verify 中とフォーカス喪失中はエンジンが 0 に落とす
        public static void SetPadVibration(float left, float right)
        {
            if (_api != null) _api->SetPadVibration(_api->Engine, left, right);
        }

        // v31 (M94h): 手触りのうち C# レーンから使える 2 本 (出力倍率と、この tick のゲートの結果)。
        // 鳴らす / 止める / 先行入力の消費は hash 対象の状態を書くのでエンジンが C# レーンからは受けない (v30 と同じ規則)
        public static bool IsSimStepping() => _api != null && _api->IsSimStepping(_api->Engine) != 0;
        public static void SetFeelOutputScale(uint channel, float scale)
        {
            if (_api != null) _api->SetFeelOutputScale(_api->Engine, channel, scale);
        }

        // v35 (M96d): かき乱しフィールドの読み取り。1 = 場の中、0 = 外 (sample は 0 埋め)。
        // 書き込み (FieldAddImpulse) は C# レーンからは受けないので糖衣を出さない
        public static bool FieldSample(MyeEntityId field, MyeVec3 pos, out MyeFieldSample sample)
        {
            sample = default;
            if (_api == null) return false;
            fixed (MyeFieldSample* p = &sample) { return _api->FieldSample(_api->Engine, field, pos, p) != 0; }
        }

        // v36 (M101): player レーンの今 tick の生マウスデルタ (GetMouseDelta はレーン 0 固定)
        public static void GetMouseDeltaFor(uint player, out int dx, out int dy)
        {
            int x = 0, y = 0;
            if (_api != null) _api->GetMouseDeltaFor(_api->Engine, player, &x, &y);
            dx = x;
            dy = y;
        }

        // ---- v13 (M52i): ネット対戦の状態 ----
        // ★返る値は機種依存 (自分がどちら側か / 実時間 / 巻き戻し回数)。
        //   sim 状態へ書き戻すと 2 台のワールドハッシュが割れる (EngineAPI.h の注記)。
        // ★そもそも C# レーンはネット中は停止している (TickServices::netLockstep) ので、
        //   ネット対戦中の C# からこれらを読む機会は無い。用意してあるのは
        //   「非ネット時に 0 / 1 が返る」を C++ と同じ形で見せるため
        public static bool NetIsConnected()
            => _api != null && _api->NetIsConnected(_api->Engine) != 0;
        public static uint NetLocalPlayer()
            => _api != null ? _api->NetLocalPlayer(_api->Engine) : 0u;
        public static uint NetPlayerCount()
            => _api != null ? _api->NetPlayerCount(_api->Engine) : 1u;
        public static float NetPingMs()
            => _api != null ? _api->NetPingMs(_api->Engine) : 0.0f;
        public static ulong NetRollbackCount()
            => _api != null ? _api->NetRollbackCount(_api->Engine) : 0ul;

        // レーン指定のアクション/軸 (M52g の入力レーン)。**こちらは決定論の内側**
        public static uint GetActionForPlayer(string name, uint player)
            => _api != null ? _api->GetActionForPlayer(_api->Engine, NameHash(name), player) : 0u;
        public static float GetAxisForPlayer(string name, uint player)
            => _api != null ? _api->GetAxisForPlayer(_api->Engine, NameHash(name), player) : 0.0f;

        // ---- v14 (M59k): 超リアル物理 (M59) の入口 ----

        // コンポーネントの付け外し。★構造変更 = アーキタイプ移動なので毎 tick は非推奨
        // (常用する ON/OFF は SetComponentField で bool を倒すほうが桁違いに安い)。
        // ★**スクリプトから呼ぶ Add / Remove はどちらも tick 末に適用される** (ADR-005)。
        //   Has が答えるのは常に「この tick の頭の状態」— 付けた直後は false、外した直後は true
        public static bool RemoveComponent(MyeEntityId id, string name)
        {
            if (_api == null) return false;
            var b = Utf8(name);
            fixed (byte* p = b) { return _api->RemoveComponentByName(_api->Engine, id, p) != 0; }
        }

        public static bool HasComponent(MyeEntityId id, string name)
        {
            if (_api == null) return false;
            var b = Utf8(name);
            fixed (byte* p = b) { return _api->HasComponentByName(_api->Engine, id, p) != 0; }
        }

        // 作用点付きの力 (1 tick 分)。端を押せば回る = 並進と回転が同時に入る
        public static bool AddForceAtPosition(MyeEntityId id, MyeVec3 force, MyeVec3 worldPoint)
            => _api != null && _api->AddForceAtPosition(_api->Engine, id, force, worldPoint) != 0;

        // 今 tick の接触の詳細。★OnCollisionEnter / Stay と LateUpdate からしか
        //   実データが返らない (Update は物理より前のフェーズ = 常に false)。
        //   決定論の要請であって行儀の問題ではない — EngineAPI.h の v14 の注記を参照
        public static bool GetContactInfo(MyeEntityId self, MyeEntityId other,
                                          out MyeContactInfo info)
        {
            info = default;
            if (_api == null) return false;
            fixed (MyeContactInfo* p = &info)
            {
                return _api->GetContactInfo(_api->Engine, self, other, p) != 0;
            }
        }

        // その点の風速 (m/s、ワールド)。PhysicsEnvironment 未設置なら false + 無風
        public static bool SampleWind(MyeVec3 point, out MyeVec3 wind)
        {
            wind = MyeVec3.Zero;
            if (_api == null) return false;
            fixed (MyeVec3* p = &wind) { return _api->SampleWind(_api->Engine, point, p) != 0; }
        }

        // ワールド XZ の地形表面 (**当たる地形**。描画の LOD やスカートの影響を受けない)
        public static bool SampleTerrainHeight(float x, float z, out float height,
                                               out MyeVec3 normal)
        {
            height = 0.0f;
            normal = MyeVec3.Up;
            if (_api == null) return false;
            fixed (float* hp = &height)
            fixed (MyeVec3* np = &normal)
            {
                return _api->SampleTerrainHeight(_api->Engine, x, z, hp, np) != 0;
            }
        }

        // スリープ (M59h)。力・速度を触るスロットは自動で起こすので明示呼びは稀
        public static bool WakeRigidbody(MyeEntityId id)
            => _api != null && _api->WakeRigidbody(_api->Engine, id) != 0;
        public static bool IsSleeping(MyeEntityId id)
            => _api != null && _api->IsSleeping(_api->Engine, id) != 0;

        // ---- v16 (M70c): UI の対話 (読み取りだけ公開する) ----
        // ★UISetFocused / LoadPersist は**あえて包まない** — どちらもハッシュ対象の
        //   sim 状態を書くので、再シムで止まる C# レーンから触らせない (MyeScript.cs の
        //   SetUIRect / SetUILayout / SetUIFocused を閉じたのと同じ理由)
        public static uint UIButtonState(MyeEntityId id)
            => _api == null ? 0u : _api->UIButtonState(_api->Engine, id);
        public static MyeEntityId UIGetFocused()
            => _api == null ? default : _api->UIGetFocused(_api->Engine);
        // v38 (M111n): InputField の本文 (読み取り)。SetInputText は本文がハッシュ対象なので包まない (UISetFocused と同じ理由)。
        // 本文は 255 バイトまで。InputField でなければ空文字
        public static string GetInputText(MyeEntityId id)
        {
            if (_api == null) return string.Empty;
            byte* buf = stackalloc byte[256];
            int n = _api->GetInputText(_api->Engine, id, buf, 256);
            return n <= 0 ? string.Empty : System.Text.Encoding.UTF8.GetString(buf, n < 255 ? n : 255);
        }
        public static MyeEntityId UIEditingInput()
            => _api == null ? MyeEntityId.Null : _api->UIEditingInput(_api->Engine);
        public static void MouseCanvasPos(out float x, out float y)
        {
            x = 0.0f; y = 0.0f;
            if (_api == null) return;
            fixed (float* px = &x) fixed (float* py = &y) { _api->MouseCanvasPos(_api->Engine, px, py); }
        }
        public static bool GetUIRect(MyeEntityId id, out float x, out float y, out float w,
                                     out float h)
        {
            x = 0.0f; y = 0.0f; w = 0.0f; h = 0.0f;
            if (_api == null) return false;
            MyeUIRect r;
            if (_api->GetUIRect(_api->Engine, id, &r) == 0) return false;
            x = r.X; y = r.Y; w = r.W; h = r.H;
            return true;
        }

        // ---- M70d: ワールド位置 (ABI 追加ゼロ — WorldMatrix を汎用フィールドで読む) ----
        // 規則は ScriptAPI.h の MyeGameObject::GetWorldPosition と**同じ 1 本**:
        //   親が無ければローカルをそのまま返す (定義上つねに同値。WorldMatrix は生成時から
        //   単位行列で存在するので「未計算」と「本当に原点」を行列からは区別できない)。
        //   親があるときだけ WorldMatrix を読む — Start はフェーズ 3 で TransformSystem
        //   (フェーズ 4) より前なので、最初の tick では原点が返る (dogfooding #3)
        private static readonly ulong _hierarchyHash = NameHash("Hierarchy");
        private static readonly ulong _hierarchyParentHash = NameHash("parent");
        private static readonly ulong _worldMatrixHash = NameHash("WorldMatrix");
        private static readonly ulong _worldMatrixValueHash = NameHash("value");

        public static MyeVec3 GetWorldPosition(MyeEntityId id)
        {
            if (_api == null) return default;
            MyeEntityId parent;
            int gotParent = _api->GetComponentField(_api->Engine, id, _hierarchyHash,
                                                    _hierarchyParentHash, &parent,
                                                    sizeof(MyeEntityId), null);
            if (gotParent != sizeof(MyeEntityId) || parent.IsNull) return GetLocalPosition(id);
            float* m = stackalloc float[16];
            int got = _api->GetComponentField(_api->Engine, id, _worldMatrixHash,
                                              _worldMatrixValueHash, m, 16 * sizeof(float), null);
            // 行優先 (XMFLOAT4X4) なので平行移動は 4 行目 = 添字 12/13/14
            if (got != 16 * sizeof(float)) return GetLocalPosition(id);
            return new MyeVec3(m[12], m[13], m[14]);
        }

        // ---- v15 (M64a): マウスルック ----
        public static void MouseDelta(out int dx, out int dy)
        {
            dx = 0; dy = 0;
            if (_api == null) return;
            fixed (int* px = &dx) fixed (int* py = &dy) { _api->GetMouseDelta(_api->Engine, px, py); }
        }

        public static void SetCursorMode(int mode)
        {
            if (_api != null) _api->SetCursorMode(_api->Engine, mode);
        }

        // ---- v21 (M78e): Compute ABI ----
        // ★C# レーンは record/verify 中に走らないため、Compute 結果を ECS/WorldHash へ
        //   書き戻す用法は禁止 (spec §4.1)。視覚効果・スクリプト内の一時利用に留めること。

        // 構造化バッファを確保し不透明ハンドルを返す。失敗は 0
        // flags は MYE_COMPUTE_BUFFER_STRUCTURED (0x01) | MYE_COMPUTE_BUFFER_UAV (0x02)
        public static ulong CreateComputeBuffer(uint count, uint stride, uint flags = 1u)
        {
            if (_api == null) return 0;
            return _api->CreateComputeBuffer(_api->Engine, count, stride, flags);
        }

        // バッファ解放。無効ハンドル・二重解放は no-op で落ちない
        public static void ReleaseComputeBuffer(ulong bufferId)
        {
            if (_api != null) _api->ReleaseComputeBuffer(_api->Engine, bufferId);
        }

        // バッファを名前でシェーダにバインド予約する
        public static bool SetComputeBuffer(string shader, string bufName, ulong bufferId)
        {
            if (_api == null) return false;
            var sb = Utf8(shader ?? "");
            var nb = Utf8(bufName ?? "");
            fixed (byte* sp = sb) fixed (byte* np = nb)
            {
                return _api->SetComputeBuffer(_api->Engine, sp, np, bufferId) != 0;
            }
        }

        // float / float4 を名前でシェーダの cbuffer にバインド予約する
        public static bool SetComputeFloat(string shader, string propName, float value)
        {
            if (_api == null) return false;
            var sb = Utf8(shader ?? "");
            var nb = Utf8(propName ?? "");
            fixed (byte* sp = sb) fixed (byte* np = nb)
            {
                return _api->SetComputeFloat(_api->Engine, sp, np, value) != 0;
            }
        }
        public static bool SetComputeFloat4(string shader, string propName,
                                             float x, float y, float z, float w)
        {
            if (_api == null) return false;
            var sb = Utf8(shader ?? "");
            var nb = Utf8(propName ?? "");
            fixed (byte* sp = sb) fixed (byte* np = nb)
            {
                return _api->SetComputeFloat4(_api->Engine, sp, np, x, y, z, w) != 0;
            }
        }

        // テクスチャを名前でシェーダにバインド予約する (assetId == 0 で失敗)
        // assetId: AssetID の value, または HashStr("white") 等の組み込みキー
        public static bool SetComputeTextureFromAsset(string shader, string texName, ulong assetId)
        {
            if (_api == null) return false;
            var sb = Utf8(shader ?? "");
            var nb = Utf8(texName ?? "");
            fixed (byte* sp = sb) fixed (byte* np = nb)
            {
                return _api->SetComputeTextureFromAsset(_api->Engine, sp, np, assetId) != 0;
            }
        }

        // シェーダをロードし、バインド済み状態を適用して (gx,gy,gz) グループで Dispatch する
        public static bool DispatchCompute(string shader, uint gx, uint gy, uint gz)
        {
            if (_api == null) return false;
            var sb = Utf8(shader ?? "");
            fixed (byte* sp = sb)
            {
                return _api->DispatchCompute(_api->Engine, sp, gx, gy, gz) != 0;
            }
        }

        // ---- v29 (M91e/g): Compute.ForEach ----
        // 公開 API は Compute.cs (MyeScripting.Compute)。ここはスロットの薄い窓口だけ
        public static ulong ComputeCreateBuffer(MyeEntityId owner, uint count, uint stride, uint kind)
            => _api != null ? _api->ComputeCreateBuffer(_api->Engine, owner, count, stride, kind) : 0;
        public static bool ComputeReleaseBuffer(ulong buffer)
            => _api != null && _api->ComputeReleaseBuffer(_api->Engine, buffer) != 0;
        public static bool ComputeWriteBuffer(ulong buffer, void* src, uint count)
            => _api != null && _api->ComputeWriteBuffer(_api->Engine, buffer, src, count) != 0;
        public static bool ComputeReadBuffer(ulong buffer, void* dst, uint count, bool wait)
            => _api != null && _api->ComputeReadBuffer(_api->Engine, buffer, dst, count, wait ? 1 : 0) != 0;
        public static ulong ComputeForEach(string kernel, uint execution, void* prm, uint paramsSize,
                                            ulong* buffers, uint bufferCount, string callerScript)
        {
            if (_api == null || kernel == null) return 0;
            var kb = Utf8(kernel);
            // callerScript が null = スクリプトのコールバックの外。エンジンは宣言なしとして失敗にする (U11)
            var sb = callerScript != null ? Utf8(callerScript) : null;
            fixed (byte* kp = kb) fixed (byte* sp = sb)
            {
                return _api->ComputeForEach(_api->Engine, kp, execution, prm, paramsSize, buffers, bufferCount, sp);
            }
        }
        public static int ComputeJobStatus(ulong job) => _api != null ? _api->ComputeJobStatus(_api->Engine, job) : 2;
        public static int ComputeJobTarget(ulong job) => _api != null ? _api->ComputeJobTarget(_api->Engine, job) : 0;
        public static bool ComputeJobWait(ulong job) => _api != null && _api->ComputeJobWait(_api->Engine, job) != 0;
        public static bool ComputeRegisterManagedKernels(MyeKernelDesc* kernels, uint count)
            => _api != null && _api->ComputeRegisterManagedKernels(_api->Engine, kernels, count) != 0;
        public static bool ComputeSetManagedDeclarations(MyeComputeDecl* decls, uint count)
            => _api != null && _api->ComputeSetManagedDeclarations(_api->Engine, decls, count) != 0;

        // ---- v30 (M93): オンラインのロビー (表示専用。sim 状態へ書き戻さない) ----
        public static uint OnlineMemberCount() => _api != null ? _api->OnlineMemberCount(_api->Engine) : 0u;
        public static uint OnlineMemberFlags(uint index) => _api != null ? _api->OnlineMemberFlags(_api->Engine, index) : 0u;
        public static string OnlineMemberName(uint index)
        {
            if (_api == null) return string.Empty;
            byte* buf = stackalloc byte[64];
            uint n = _api->OnlineMemberName(_api->Engine, index, buf, 64);
            return System.Text.Encoding.UTF8.GetString(buf, (int)n);
        }
        public static string OnlineJoinCode()
        {
            if (_api == null) return string.Empty;
            byte* buf = stackalloc byte[16];
            uint n = _api->OnlineJoinCode(_api->Engine, buf, 16);
            return System.Text.Encoding.UTF8.GetString(buf, (int)n);
        }

        // ---- v31 (M94n): 2D (無回転の箱のクエリとタイルマップ。書き込みは sim 状態なので tick の中で呼ぶ) ----
        public static int OverlapBoxMasked(MyeVec3 center, MyeVec3 halfExtents, uint mask, MyeEntityId[] outEntities)
        {
            if (_api == null) return 0;
            fixed (MyeEntityId* p = outEntities)
            {
                return _api->OverlapBoxMasked(_api->Engine, center, halfExtents, mask, p, outEntities?.Length ?? 0);
            }
        }
        public static bool BoxCast(MyeVec3 origin, MyeVec3 halfExtents, MyeVec3 dir, float maxDist, uint mask,
                                   out MyeRaycastHit hit)
        {
            hit = default;
            if (_api == null) return false;
            fixed (MyeRaycastHit* p = &hit)
            {
                return _api->BoxCast(_api->Engine, origin, halfExtents, dir, maxDist, mask, p) != 0;
            }
        }
        public static ulong SpriteByName(string texturePath, string spriteName)
        {
            if (_api == null) return 0;
            var t = Utf8(texturePath ?? "");
            var n = Utf8(spriteName ?? "");
            fixed (byte* pt = t)
            fixed (byte* pn = n)
            {
                return _api->SpriteByName(_api->Engine, pt, pn);
            }
        }
        public static uint TilemapGetCell(MyeEntityId map, int layer, int cx, int cy)
            => _api != null ? _api->TilemapGetCell(_api->Engine, map, layer, cx, cy) : 0u;
        public static bool TilemapSetCell(MyeEntityId map, int layer, int cx, int cy, uint value)
            => _api != null && _api->TilemapSetCell(_api->Engine, map, layer, cx, cy, value) != 0;
        public static int TilemapFillRect(MyeEntityId map, int layer, int x0, int y0, int x1, int y1, uint value)
            => _api != null ? _api->TilemapFillRect(_api->Engine, map, layer, x0, y0, x1, y1, value) : 0;
        public static int TilemapDamageCell(MyeEntityId map, int layer, int cx, int cy, int amount)
            => _api != null ? _api->TilemapDamageCell(_api->Engine, map, layer, cx, cy, amount) : -1;
        public static bool TilemapWorldToCell(MyeEntityId map, MyeVec3 worldPos, out int cx, out int cy)
        {
            cx = 0;
            cy = 0;
            if (_api == null) return false;
            int x = 0, y = 0;
            if (_api->TilemapWorldToCell(_api->Engine, map, worldPos, &x, &y) == 0) return false;
            cx = x;
            cy = y;
            return true;
        }
        public static bool TilemapCellToWorld(MyeEntityId map, int cx, int cy, out MyeVec3 pos)
        {
            pos = default;
            if (_api == null) return false;
            fixed (MyeVec3* p = &pos)
            {
                return _api->TilemapCellToWorld(_api->Engine, map, cx, cy, p) != 0;
            }
        }
        public static bool TilemapGetBounds(MyeEntityId map, int layer, out int minX, out int minY, out int maxX, out int maxY)
        {
            minX = 0; minY = 0; maxX = 0; maxY = 0;
            if (_api == null) return false;
            int a = 0, b = 0, c = 0, d = 0;
            if (_api->TilemapGetBounds(_api->Engine, map, layer, &a, &b, &c, &d) == 0) return false;
            minX = a; minY = b; maxX = c; maxY = d;
            return true;
        }

        // ---- v22 (M80l): 破壊への損傷 ----
        // entity は Destructible のルートか、その破片のどちらでもよい。radius<=0 は
        // 最寄りの 1 破片へ amount をそのまま加算する。呼んだ瞬間に damage へ書く
        public static void ApplyFractureDamage(MyeEntityId entity, MyeVec3 point, float radius,
                                               float amount)
        {
            if (_api != null) _api->ApplyFractureDamage(_api->Engine, entity, point, radius, amount);
        }

        // ---- v24 (M82i): NavMesh。座標はワールド。クエリは agentTypeId が合う最初の Surface で行い、
        //   Surface が未読み込み (シーンを読んだ最初の tick を含む) なら false / 0 を返す ----
        // 目的地を書いて歩かせる / 止める (NavMeshAgent 非所持は false)
        public static bool NavSetDestination(MyeEntityId entity, MyeVec3 destination)
            => _api != null && _api->NavSetDestination(_api->Engine, entity, destination) != 0;
        public static bool NavStop(MyeEntityId entity)
            => _api != null && _api->NavStop(_api->Engine, entity) != 0;

        public static bool NavGetAgentState(MyeEntityId entity, out MyeNavAgentState state)
        {
            state = default;
            if (_api == null) return false;
            fixed (MyeNavAgentState* p = &state)
            {
                return _api->NavGetAgentState(_api->Engine, entity, p) != 0;
            }
        }

        // from から to への経路の角を corners へ書き、書いた数を返す (0 = 失敗)。
        // 届かない目的地は届く限りの最寄りまでで partial = true
        public static int NavFindPath(int agentTypeId, MyeVec3 from, MyeVec3 to, uint areaMask,
                                      MyeVec3[] corners, out bool partial)
        {
            partial = false;
            if (_api == null || corners == null || corners.Length == 0) return 0;
            int part = 0;
            int count;
            fixed (MyeVec3* p = corners)
            {
                count = _api->NavFindPath(_api->Engine, agentTypeId, from, to, areaMask, p,
                                          corners.Length, &part);
            }
            partial = part != 0;
            return count;
        }

        // pos の最寄りのナビメッシュ上の点 (extents は探す範囲の半径)
        public static bool NavSamplePosition(int agentTypeId, MyeVec3 pos, MyeVec3 extents,
                                             uint areaMask, out MyeVec3 point)
        {
            point = MyeVec3.Zero;
            if (_api == null) return false;
            fixed (MyeVec3* p = &point)
            {
                return _api->NavSamplePosition(_api->Engine, agentTypeId, pos, extents, areaMask, p) != 0;
            }
        }

        // ナビメッシュの上を from から to へ歩く線が壁で止まるか (hit.Hit)。from が乗らなければ false
        public static bool NavRaycast(int agentTypeId, MyeVec3 from, MyeVec3 to, uint areaMask,
                                      out MyeNavRaycastHit hit)
        {
            hit = default;
            if (_api == null) return false;
            fixed (MyeNavRaycastHit* p = &hit)
            {
                return _api->NavRaycast(_api->Engine, agentTypeId, from, to, areaMask, p) != 0;
            }
        }

        // center を中心とする半径 radius の円の中の、ナビメッシュ上のランダム点 (World の RNG を引く。
        // center の近傍にナビメッシュが無いなどの早い失敗では引かない。つながっているかは見ない)
        public static bool NavFindRandomPoint(int agentTypeId, MyeVec3 center, float radius,
                                              uint areaMask, out MyeVec3 point)
        {
            point = MyeVec3.Zero;
            if (_api == null) return false;
            fixed (MyeVec3* p = &point)
            {
                return _api->NavFindRandomPoint(_api->Engine, agentTypeId, center, radius, areaMask, p) != 0;
            }
        }

        // Manual の Link で止まっている Agent に完了を通知する
        public static bool NavCompleteLink(MyeEntityId entity)
            => _api != null && _api->NavCompleteLink(_api->Engine, entity) != 0;

        // ---- v26 (M84d2): NavMesh の続き ----
        // pos の最寄りのナビメッシュ上の点へ瞬間移動させる (目的地は保つ)
        public static bool NavWarp(MyeEntityId entity, MyeVec3 pos)
            => _api != null && _api->NavWarp(_api->Engine, entity, pos) != 0;

        // Agent の今の位置から target への経路を引く (歩かせない)
        public static bool NavCalculatePath(MyeEntityId entity, MyeVec3 target, ref MyeNavPath path)
        {
            path.Status = 0;
            if (_api == null) return false;
            fixed (MyeNavPath* p = &path)
            {
                return _api->NavCalculatePath(_api->Engine, entity, target, p) != 0;
            }
        }

        // path を経路にして歩かせる (引いた後に離れた / タイルが作り直されたなら false)
        public static bool NavSetPath(MyeEntityId entity, ref MyeNavPath path)
        {
            if (_api == null) return false;
            fixed (MyeNavPath* p = &path)
            {
                return _api->NavSetPath(_api->Engine, entity, p) != 0;
            }
        }

        // クエリ 4 種の .navfilter.json 付き (navFilter は資産の GUID、0 = 無し)
        public static int NavFindPathFiltered(int agentTypeId, MyeVec3 from, MyeVec3 to, uint areaMask, ulong navFilter,
                                              MyeVec3[] corners, out bool partial)
        {
            partial = false;
            if (_api == null || corners == null || corners.Length == 0) return 0;
            int part = 0;
            int count;
            fixed (MyeVec3* p = corners)
            {
                count = _api->NavFindPathFiltered(_api->Engine, agentTypeId, from, to, areaMask, navFilter, p,
                                                  corners.Length, &part);
            }
            partial = part != 0;
            return count;
        }

        public static bool NavSamplePositionFiltered(int agentTypeId, MyeVec3 pos, MyeVec3 extents, uint areaMask,
                                                     ulong navFilter, out MyeVec3 point)
        {
            point = MyeVec3.Zero;
            if (_api == null) return false;
            fixed (MyeVec3* p = &point)
            {
                return _api->NavSamplePositionFiltered(_api->Engine, agentTypeId, pos, extents, areaMask, navFilter, p) != 0;
            }
        }

        public static bool NavRaycastFiltered(int agentTypeId, MyeVec3 from, MyeVec3 to, uint areaMask, ulong navFilter,
                                              out MyeNavRaycastHit hit)
        {
            hit = default;
            if (_api == null) return false;
            fixed (MyeNavRaycastHit* p = &hit)
            {
                return _api->NavRaycastFiltered(_api->Engine, agentTypeId, from, to, areaMask, navFilter, p) != 0;
            }
        }

        public static bool NavFindRandomPointFiltered(int agentTypeId, MyeVec3 center, float radius, uint areaMask,
                                                      ulong navFilter, out MyeVec3 point)
        {
            point = MyeVec3.Zero;
            if (_api == null) return false;
            fixed (MyeVec3* p = &point)
            {
                return _api->NavFindRandomPointFiltered(_api->Engine, agentTypeId, center, radius, areaMask, navFilter, p) != 0;
            }
        }

        // ---- v25 (M83b): AI の知覚。結果は前の tick の知覚のフェーズが書いた値 ----
        // pos で音を鳴らす (hearingMode = Distance の AIPerception が距離の減衰で聞く)。戻り値は聞こえた数
        public static int PerceptionReportNoise(MyeVec3 pos, float loudness, float range, MyeEntityId instigator)
            => _api != null ? _api->PerceptionReportNoise(_api->Engine, pos, loudness, range, instigator) : 0;
        // victim が instigator から amount のダメージを受けたと知らせる (見えなくても攻撃者を知覚する)
        public static bool PerceptionReportDamage(MyeEntityId victim, MyeEntityId instigator, float amount, MyeVec3 hitPos)
            => _api != null && _api->PerceptionReportDamage(_api->Engine, victim, instigator, amount, hitPos) != 0;
        // observer が知覚している相手の数 (0..8)
        public static int PerceptionGetCount(MyeEntityId observer)
            => _api != null ? _api->PerceptionGetCount(_api->Engine, observer) : 0;
        // index 番目 (相手のエンティティキー順)
        public static bool PerceptionGet(MyeEntityId observer, int index, out MyePercept percept)
        {
            percept = default;
            if (_api == null) return false;
            fixed (MyePercept* p = &percept)
            {
                return _api->PerceptionGet(_api->Engine, observer, index, p) != 0;
            }
        }
        // observer から target が今見えるか (結果へは書かない)
        public static bool PerceptionCanSee(MyeEntityId observer, MyeEntityId target)
            => _api != null && _api->PerceptionCanSee(_api->Engine, observer, target) != 0;

        // ---- v27 (M85l): ビヘイビアツリー。キーは NameHash(名前)。イベントは tick N に送った分が tick N+1 の頭に配られる ----
        public static bool BtGetBlackboard(MyeEntityId entity, ulong keyHash, out MyeBbValue value)
        {
            value = default;
            if (_api == null) return false;
            fixed (MyeBbValue* p = &value)
            {
                return _api->BtGetBlackboard(_api->Engine, entity, keyHash, p) != 0;
            }
        }
        public static bool BtSetBlackboard(MyeEntityId entity, ulong keyHash, in MyeBbValue value)
        {
            if (_api == null) return false;
            fixed (MyeBbValue* p = &value)
            {
                return _api->BtSetBlackboard(_api->Engine, entity, keyHash, p) != 0;
            }
        }
        public static bool BtSendEvent(MyeEntityId sender, MyeEntityId target, ulong nameHash, in MyeBtEventPayload payload)
        {
            if (_api == null) return false;
            fixed (MyeBtEventPayload* p = &payload)
            {
                return _api->BtSendEvent(_api->Engine, sender, target, nameHash, p) != 0;
            }
        }
        public static int BtEventCount(MyeEntityId self)
            => _api != null ? _api->BtEventCount(_api->Engine, self) : 0;
        public static bool BtGetEvent(MyeEntityId self, int index, out MyeBtEvent ev)
        {
            ev = default;
            if (_api == null) return false;
            fixed (MyeBtEvent* p = &ev)
            {
                return _api->BtGetEvent(_api->Engine, self, index, p) != 0;
            }
        }
        public static bool AnimatorPlay(MyeEntityId entity, ulong stateNameHash, int durationTicks)
            => _api != null && _api->AnimatorPlay(_api->Engine, entity, stateNameHash, durationTicks) != 0;
        // ヒットストップ: Animator を ticks tick 止める (上書き、負は 0)。Animator が無ければ false
        public static bool AnimatorSetPause(MyeEntityId entity, int ticks)
            => _api != null && _api->AnimatorSetPause(_api->Engine, entity, ticks) != 0;
        // 停止の残り tick。Animator が無い / API が無いときは -1
        public static int AnimatorGetPause(MyeEntityId entity)
            => _api != null ? _api->AnimatorGetPause(_api->Engine, entity) : -1;
        public static bool BtRestart(MyeEntityId entity)
            => _api != null && _api->BtRestart(_api->Engine, entity) != 0;

        // ---- v28 (M89c): Animator の型付きパラメータとステート。名前は NameHash(名前)。宣言と違う型の Set は false ----
        public static bool AnimatorSetFloat(MyeEntityId entity, ulong paramNameHash, float value)
            => _api != null && _api->AnimatorSetFloat(_api->Engine, entity, paramNameHash, value) != 0;
        public static bool AnimatorSetInt(MyeEntityId entity, ulong paramNameHash, int value)
            => _api != null && _api->AnimatorSetInt(_api->Engine, entity, paramNameHash, value) != 0;
        public static bool AnimatorSetBool(MyeEntityId entity, ulong paramNameHash, bool value)
            => _api != null && _api->AnimatorSetBool(_api->Engine, entity, paramNameHash, value ? 1 : 0) != 0;
        public static bool AnimatorSetTrigger(MyeEntityId entity, ulong paramNameHash)
            => _api != null && _api->AnimatorSetTrigger(_api->Engine, entity, paramNameHash) != 0;
        public static bool AnimatorGetParam(MyeEntityId entity, ulong paramNameHash, out MyeAnimatorParam value)
        {
            value = default;
            if (_api == null) return false;
            fixed (MyeAnimatorParam* p = &value)
            {
                return _api->AnimatorGetParam(_api->Engine, entity, paramNameHash, p) != 0;
            }
        }
        public static bool AnimatorGetState(MyeEntityId entity, out MyeAnimatorState state)
        {
            state = default;
            if (_api == null) return false;
            fixed (MyeAnimatorState* p = &state)
            {
                return _api->AnimatorGetState(_api->Engine, entity, p) != 0;
            }
        }
    }
}
