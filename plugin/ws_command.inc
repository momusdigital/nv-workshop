// ws_command.inc: F4's command mode in build mode (D3, the creator 20 Dec: "exactly as Fallout 4"; what differs: it can't
// be started from talk, companions can't be ordered, and nobody answers with a voice line). Included after
// ws_supply.inc (it uses settlers, supply and trade); menu and build call it through the declarations in nvworkshop.cpp.
//
// Read from F4 1.10.163 (audit/D3_COMMAND_MODE.md has the map):
// - WorkshopMenu::HandleEvent 0x140befe80 (open: its disassembly), the actor branches:
//     Accept / Activate with a living actor picked: it has the WorkshopAllowCommand keyword -> Actor::SetCommandState
//       (true, true), else the HUD's sWorkshopNPCCommandFail; with no actor picked and one commanded ->
//       PlayerCharacter::ActivatePickRef (the command on the crosshair's target)
//     XButton (our X, scrap's key) with a living actor that has WorkshopAllowMove: nsWS_Caravan::ShowMenu with
//       sWNPCConfirmNewHome (the settlement list; WorkshopNPCScript OnWorkshopNPCTransfer -> AddActorToWorkshopPUBLIC),
//       else sWorkshopNPCMoveFail
//     RShoulder (our Q: F4's recenter key, as ours) with an actor: Local Leader rank 1 -> the caravan menu (a supply
//       line), else sWorkshopNPCCaravanFail
//     Cancel (Tab) with an actor commanded: SetCommandState(false) and build mode stays
// - Actor::SetCommandState 0x140d8a3b0: on, the actor stops its idle and moving, head-tracks the player, and becomes
//   the player's one commanded actor (another commanded one is let go); off, it says its favor-done line
// - PlayerCharacter::EvaluateForCommandType 0x140eb6490 in the workshop command state: a target with the workshop
//   keyword (any built piece) -> COMMAND_ASSIGN; an inventory item -> ASSIGN; an actor -> none; no target -> MOVE
// - UIUtils::GetHUDTextForCommandOnTarget 0x1412be630: the prompt is sHUDCommandAssign / sHUDCommandMove
// - ActivatePickRef 0x140eacf30: no pick ref and an actor commanded -> FindTravelCommandLocation (the spot aimed at)
// - WorkshopNPCScript OnCommandModeGiveCommand (10 = ASSIGN) -> WorkshopObjectScript ActivatedByWorkshopActor
//   (psc 402-412): bAllowPlayerAssignment; RequiresActor or IsBed: AssignActorToObject, the "assigned" message,
//   StartAssignmentTimer; RecalculateResources unless a bed; setDoingFavor(false) either way (the command ends)
// - WorkshopNPCScript StartCommandState / OnTimer: the command state lasts while the settler is in the build area
// - WorkshopMenu::~WorkshopMenu: SetCommandState(false) when workshop mode closes
// APPROX(no-command-voice): New Vegas settlers have no command lines (SayCommand, the confirm topic). APPROX(local-
// leader): New Vegas has no Local Leader; the supply line is offered as the settler dialog's is.

namespace command
{
UInt32 g_ref = 0;           // the settler commanded (F4's hActorDoingPlayerCommand)
UInt32& g_marker = settlers::g_walkMarks[0];  // the Move spot (an XMarker), reused
int g_commands = 0, g_assigns = 0, g_moves = 0, g_homes = 0, g_ends = 0, g_fails = 0;  // tests
std::string g_lastEnd;      // tests: why the last command state ended
bool g_talk = false;        // the command came from talking (StartTalk): no build mode needed
DWORD g_talkAt = 0;         // when it began or ended: the E of the dialog, or of the command, is not another one

const UInt32 kXMarkerBase = 0x0000003B;  // XMarker (STAT)
const float kReach = 700.f;              // the crosshair's reach in build mode (CrosshairPiece's)

settlers::Settler* Commanded()
{
    settlers::Settler* s = g_ref ? settlers::Find(g_ref) : nullptr;
    return s;
}

// the eye ray and where it hits (build mode's crosshair)
bool Ray(float eye[3], float dir[3], float hit[3], float* hitDist)
{
    void* p = Player();
    if (!p)
        return false;
    float* pp = RefPos(p);
    float* pr = RefRot(p);
    const float cp = cosf(pr[0]);
    EyePos(p, eye);
    dir[0] = sinf(pr[2]) * cp, dir[1] = cosf(pr[2]) * cp, dir[2] = -sinf(pr[0]);
    float to[3] = {eye[0] + dir[0] * kReach, eye[1] + dir[1] * kReach, eye[2] + dir[2] * kReach};
    if (!Raycast(p, eye, to, hit))
    {
        *hitDist = 1e9f;
        return false;
    }
    *hitDist = sqrtf((hit[0] - eye[0]) * (hit[0] - eye[0]) + (hit[1] - eye[1]) * (hit[1] - eye[1]) +
                     (hit[2] - eye[2]) * (hit[2] - eye[2]));
    return true;
}

// the living settler under the crosshair (the menu's pick ref when it is an actor): the nearest along the ray whose
// body (a 40-unit column from its feet to 120 up) the ray passes, nearer than what the ray hits beyond it
void* AimedSettler()
{
    float eye[3], dir[3], hit[3], hd;
    Ray(eye, dir, hit, &hd);
    void* best = nullptr;
    float bestT = 1e9f;
    for (const settlers::Settler& s : settlers::g_settlers)
    {
        void* a = LookupForm(s.ref);
        if (!a || !Get3D(a) || settlers::IsDead(a) || (*(UInt32*)((char*)a + 0x08) & 0x820))
            continue;
        float* ap = RefPos(a);
        for (float h : {30.f, 70.f, 110.f})
        {
            const float c[3] = {ap[0] - eye[0], ap[1] - eye[1], ap[2] + h - eye[2]};
            const float t = c[0] * dir[0] + c[1] * dir[1] + c[2] * dir[2];
            if (t < 0.f || t > kReach || t > hd + 60.f)
                continue;
            const float q[3] = {c[0] - dir[0] * t, c[1] - dir[1] * t, c[2] - dir[2] * t};
            if (q[0] * q[0] + q[1] * q[1] + q[2] * q[2] <= 40.f * 40.f && t < bestT)
                bestT = t, best = a;
        }
    }
    return best;
}

// F4's SetCommandState(false): build mode stays (Cancel), or it closed (~WorkshopMenu), or the settler left the area
void End(const char* why)
{
    settlers::Settler* s = Commanded();
    void* a = g_ref ? LookupForm(g_ref) : nullptr;
    if (a)
        RunCmd(a, "SetRestrained 0"), RunCmd(a, "StopLook");  // (Look's target, ExtraTarget 0x46, is saved with it)
    settlers::g_commandHeld = 0;
    if (s)
        settlers::UpdateAI(*s, true);
    Log("command: %08X let go (%s)", g_ref, why);
    g_lastEnd = why;
    if (g_talk)
        g_talk = false, g_talkAt = GetTickCount();
    g_ref = 0;
    ++g_ends;
}

// a load, a new game: the ids are other refs' now (settlers::Rebuild lets go anyone saved while commanded)
void OnMsg(NVSEMessage* msg)
{
    if (msg->type == kMessage_PreLoadGame || msg->type == kMessage_NewGame || msg->type == kMessage_ExitToMainMenu)
        g_ref = 0, g_marker = 0, settlers::g_commandHeld = 0, g_talk = false, g_talkAt = 0;
}

// F4's SetCommandState(true, true): the settler stops and faces the player; the one commanded before is let go
void Start(void* a)
{
    if (g_ref && g_ref != FormID(a))
        End("another commanded");
    g_ref = FormID(a);
    settlers::LeaveBell(g_ref);
    settlers::g_commandHeld = g_ref;  // UpdateAI leaves it alone while commanded
    RunCmd(a, "SetRestrained 1");  // F4: StopCurrentIdle, StopMoving
    RunCmd(a, "Look player");      // F4: SetScriptHeadTrackTarget(player)
    ++g_commands;
    Log("command: %08X commanded", g_ref);
}

// Fallout 4's StartCommandState (npc 202), run by "Yes" to a new settler (TIF 00212B7F) and by our "Work here": the same
// command state without build mode, for as long as the settler is within the settlement (npc OnTimer)
void StartTalk(void* a)
{
    Start(a);
    g_talk = !build::g_mode, g_talkAt = GetTickCount();
    settlers::Msg("Show %s the job: look at a crop, a post, a store or a bed and press E.", settlers::FullNameOf(BaseForm(a)));
}
bool Talking() { return g_talk || (g_talkAt && GetTickCount() - g_talkAt < 500); }

// ActivatedByWorkshopActor (wo 402-412) on piece t
void Assign(void* t)
{
    settlers::Settler* s = Commanded();
    if (!s)
        return;
    std::string why;
    const settlers::Rating* r = settlers::RateOf(t);
    const bool takes = r && (r->bed || settlers::Assignable(r));  // RequiresActor or IsBed
    UInt32 ref = g_ref;
    End("given a job");  // setDoingFavor(false) first (wo 591)
    s = settlers::Find(ref);
    if (!s)
        return;
    if (takes && settlers::Assign(*s, t, &why))
    {
        s->orderedAt = GetTickCount();  // StartAssignmentTimer (wo 599)
        ++g_assigns;
        if (!r->bed)
            settlers::Recalculate();  // wo 601-604
        settlers::UpdateAI(*s, true);
        settlers::Msg("%s assigned.", settlers::FullNameOf(LookupForm(s->base)));
        Log("command: %08X assigned to %08X", ref, FormID(t));
    }
    else if (takes)
        Log("command: %08X not assigned to %08X: %s", ref, FormID(t), why.c_str());
    else
        Log("command: %08X: %08X takes no one (no RequiresActor, not a bed): the command ends", ref, FormID(t));
}

// the travel command (FindTravelCommandLocation): the settler walks to the spot aimed at and stays commanded
void MoveTo(const float spot[3])
{
    void* a = g_ref ? LookupForm(g_ref) : nullptr;
    if (!a)
        return;
    void* m = g_marker ? LookupForm(g_marker) : nullptr;
    if (m && (!BaseForm(m) || FormID(BaseForm(m)) != kXMarkerBase || build::IsGone(m)))
        m = nullptr;
    if (!m)
    {
        m = settlers::PlaceAt(kXMarkerBase, kFormType_Reference, spot[0], spot[1], spot[2]);
        if (!m)
            return;
        SetRefPersists(m, true);
        g_marker = FormID(m);
    }
    else
        RunCmd(m, "SetPos X %.1f", spot[0]), RunCmd(m, "SetPos Y %.1f", spot[1]), RunCmd(m, "SetPos Z %.1f", spot[2]);
    RunCmd(a, "SetRestrained 0");
    RunCmd(a, "SetLinkedRef %08X", g_marker);
    RunCmd(a, "AddScriptPackage %08X", settlers::kPkgPost);  // travel to the linked ref
    RunCmd(a, "EvaluatePackage");
    ++g_moves;
    Log("command: %08X sent to %.0f %.0f %.0f", g_ref, spot[0], spot[1], spot[2]);
}

// OnWorkshopNPCTransfer -> AddActorToWorkshopPUBLIC (wp 1886-2016): off its old settlement's jobs and bed (and a
// supply line: UnassignActor's caravan part), no newcomer any more (bNewSettler), its new home's id, that one's happiness
// when nobody lived there, a bed there when it has one; it walks there
void MoveHome(UInt32 ref, int to)
{
    settlers::Settler* s = settlers::Find(ref);
    if (!s)
        return;
    const int from = settlers::SiteOf(*s);
    if (from == to)
        return;
    if (supply::IsProvisioner(ref))
        supply::Stop(ref, "moved to another settlement");
    s = settlers::Find(ref);
    if (!s)
        return;
    s->work.clear();
    settlers::ReleaseBed(*s);
    auto ar = wsdaily::g_arrive.find(ref);  // its first day keeps its length on the new site's clock (as PortAssignWork)
    if (ar != wsdaily::g_arrive.end())
        ar->second += (float)(wsdaily::UpdatesOf(to) - wsdaily::UpdatesOf(from));
    s->fresh = false;
    const bool first = wsdaily::Empty(to);
    s->home = to;
    s->aiTarget = 0;
    if (first)
        wsdaily::FirstCame(to);  // bResetMode is false here (npc OnWorkshopNPCTransfer)
    settlers::AssignBeds();  // TryToAssignBedToActor (wp 2002)
    settlers::Recalculate();
    wsdaily::WriteVarsAll();
    if ((s = settlers::Find(ref)) != nullptr)
        settlers::UpdateAI(*s, true);
    ++g_homes;
    settlers::Msg("%s is moving to %s.", settlers::FullNameOf(LookupForm(s ? s->base : 0)), wsdaily::NameOf(to));
    Log("command: %08X moves home from %d to %d", ref, from, to);
}

// Workshop_CaravanMenu's list (0x140c019b0): a settlement with 10 + the player's Charisma people is greyed out, for a new
// home only (a supply line may go there). Here it says so, and picking it asks again.
void ShowHomes(UInt32 ref, int offset = 0)
{
    settlers::Settler* s = settlers::Find(ref);
    const int home = s ? settlers::SiteOf(*s) : -1;
    std::vector<trade::Btn> all;
    for (int j : trade::Owned())
        if (j != home)
        {
            const bool full = trade::PeopleOf(j) >= nvws::settlement::kBaseMaxNPCs + wsdaily::Charisma();
            all.push_back({wsdaily::NameOf(j) + std::string(full ? " (full)" : ""), [ref, j, offset, full]() {
                               if (full)
                                   ShowHomes(ref, offset);
                               else
                                   MoveHome(ref, j);
                           }});
        }
    std::vector<trade::Btn> bs = trade::PageOf(all, offset, [ref](int o) { ShowHomes(ref, o); });
    trade::Ask("newhome", "Send this settler to:", bs);
}

// the command on what the crosshair is on (EvaluateForCommandType with the workshop command state)
enum Kind { kNone, kAssign, kMove, kRecommand };
Kind Evaluate(void** target, float spot[3])
{
    *target = nullptr;
    if (void* a = AimedSettler())
    {
        *target = a;
        return FormID(a) == g_ref ? kNone : kRecommand;  // an actor: no command (another settler: commanded instead)
    }
    void* t = build::g_mode ? (build::TargetRef() ? LookupForm(build::TargetRef()) : nullptr) : build::CrosshairPiece();
    if (t)
    {
        *target = t;
        return kAssign;  // a built piece: the workshop keyword
    }
    float eye[3], dir[3], hd;
    if (!Ray(eye, dir, spot, &hd))
        return kNone;  // nothing in reach: F4 plays UIVATSNoTarget
    return kMove;
}

// the key bar's line, or "" when command mode has nothing to say (menu::FreeHint)
std::string Hint()
{
    if (!build::g_mode)
        return "";
    if (Commanded())
    {
        void* t;
        float spot[3];
        switch (Evaluate(&t, spot))
        {
        case kAssign: return "E) ASSIGN   TAB) CANCEL";
        case kMove: return "E) MOVE   TAB) CANCEL";
        case kRecommand: return "E) COMMAND   TAB) CANCEL";
        default: return "TAB) CANCEL";
        }
    }
    if (AimedSettler())
        return "E) COMMAND   X) MOVE   Q) SUPPLY LINE   TAB) LEAVE";
    return "";
}

// E in free build mode (menu, before it opens the build menu): true when command mode took it
bool TakeE()
{
    if (!build::g_mode)
        return false;
    void* t;
    float spot[3];
    if (Commanded())
    {
        switch (Evaluate(&t, spot))
        {
        case kAssign: Assign(t); break;
        case kMove: MoveTo(spot); break;
        case kRecommand: Start(t); break;
        default: break;
        }
        return true;
    }
    if (void* a = AimedSettler())
    {
        Start(a);  // every settler has WorkshopAllowCommand (WorkshopNPCScript SetCommandable on its workshop status)
        return true;
    }
    return false;
}

// X, Q and Tab in free build mode (build's keys, before scrap): true when command mode took it
bool TakeKey(int vk)
{
    if (!build::g_mode)
        return false;
    if (vk == VK_TAB && Commanded())
    {
        End("cancel");  // build mode stays
        return true;
    }
    if (Commanded())
        return false;
    void* a = (vk == 'X' || vk == 'Q') ? AimedSettler() : nullptr;
    if (!a)
        return false;
    if (vk == 'X')
        ShowHomes(FormID(a));
    else
    {
        // (Q is New Vegas's Auto-Move too: menu::NoAutoMove cancels it in build mode)
        supply::ShowDestinations(FormID(a));
    }
    return true;
}

// each frame: the command state ends when workshop mode closes, the settler dies or goes, or it leaves the build area
void Frame()
{
    if (!g_ref)
        return;
    void* a = LookupForm(g_ref);
    if (g_talk && build::g_mode)
        g_talk = false;  // build mode's command mode from here on
    if (!g_talk && !menu::WorkshopOpen())  // ~WorkshopMenu: workshop mode left
        End("workshop mode closed");
    else if (!a || !Commanded() || settlers::IsDead(a))
        End("gone");
    else if (!menu::InBuildArea(RefPos(a)[0], RefPos(a)[1]))
        End("left the build area");
    else if (g_talk && settle::At(RefPos(a)) < 0)
        End("left the settlement");
    else if (g_talk && GetTickCount() - g_talkAt >= 500 && !menu::KeysElsewhere() && menu::EPressed())
    {
        menu::ETaken();
        void* t;
        float spot[3];
        switch (Evaluate(&t, spot))
        {
        case kAssign: Assign(t); break;
        case kMove: MoveTo(spot); break;
        case kRecommand: StartTalk(t); break;
        default:
            if (t)
                End("let go");  // E on the settler itself
        }
    }
}

// What the settler under the crosshair is assigned to, lit as the picked piece is (24 Dec, the parity reviews). F4's
// SetSelectedEditItem 0x1402077d0 calls HighlightAssignedReferences 0x140208c20 for a living actor: with nobody commanded,
// every reference linked to the workshop whose owner is that actor (0x140214fa0) gets the pick's own highlight. A piece
// doesn't light its settler: only actors own things. Ours: its jobs and its bed.
std::vector<UInt32> g_lit;
void Light(bool on)  // build::Tick, each time it looks for the aimed piece; off when build mode ends
{
    std::vector<UInt32> want;
    if (on && !g_ref)
        if (void* a = AimedSettler())
            if (settlers::Settler* s = settlers::Find(FormID(a)))
            {
                want = s->work;
                if (s->bed)
                    want.push_back(s->bed);
            }
    for (UInt32 id : g_lit)
        if (id != build::TargetRef() && std::find(want.begin(), want.end(), id) == want.end())
            if (void* r = LookupForm(id))
                build::Outline(r, 0);
    for (UInt32 id : want)
        if (void* r = LookupForm(id))
            if (Get3D(r))
                build::Outline(r, 3);
    g_lit.swap(want);
}

#ifdef NVWS_TESTBUS
bool Value(void*, const std::string& prop, float& v)
{
    if (prop == "ws_command_ref") v = (float)(g_ref & 0xFFFFFF);
    else if (prop == "ws_command_commands") v = (float)g_commands;
    else if (prop == "ws_command_assigns") v = (float)g_assigns;
    else if (prop == "ws_command_moves") v = (float)g_moves;
    else if (prop == "ws_command_homes") v = (float)g_homes;
    else if (prop == "ws_command_ends") v = (float)g_ends;
    else if (prop == "ws_command_lit") v = (float)g_lit.size();
    else if (prop == "ws_command_aimed") v = AimedSettler() ? (float)(FormID(AimedSettler()) & 0xFFFFFF) : 0.f;
    else
        return false;
    return true;
}
int Verb(const std::vector<std::string>& t, const std::string&, void*, DWORD)
{
    if (t[0] == "ws_command_state")
    {
        modlab::Out("ws_command_state: ref %08X hint [%s] aimed %08X last end [%s] commands %d assigns %d moves %d "
                    "homes %d", g_ref, Hint().c_str(), AimedSettler() ? FormID(AimedSettler()) : 0, g_lastEnd.c_str(),
                    g_commands, g_assigns, g_moves, g_homes);
        if (t.size() >= 2)  // ws_command_state SETTLER: its home site, and whether it is held still
            if (void* a = ResolveRefToken(t[1]))
                if (settlers::Settler* s = settlers::Find(FormID(a)))
                    modlab::Value("ws_command_site", (float)settlers::SiteOf(*s));
        return 1;
    }
    if (t[0] == "ws_command_order" && t.size() >= 3)  // SETTLER PIECE: E on the settler, then E on the piece
    {
        void *a = ResolveRefToken(t[1]), *p = ResolveRefToken(t[2]);
        if (a && p)
            Start(a), Assign(p);
        modlab::Out("ws_command_order: %s", a && p ? g_lastEnd.c_str() : "no");
        return 1;
    }
    if (t[0] == "ws_command_home" && t.size() >= 3)  // SETTLER SITEID: the Move list's pick (the list is a menu)
    {
        int j = settle::Find(t[2]);
        void* a = ResolveRefToken(t[1]);
        if (a && j >= 0)
            MoveHome(FormID(a), j);
        modlab::Out("ws_command_home: %s", a && j >= 0 ? "ok" : "no");
        return 1;
    }
    return 0;
}
#endif
}  // namespace command
