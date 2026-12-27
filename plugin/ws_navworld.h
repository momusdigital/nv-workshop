// ws_navworld.h: what the settlement navmesh is made from (ws_navbuild.h makes it, ws_navbuild.inc reads the game into it
// and puts the result back). No engine types: the same code runs offline on a dump (tools/navbuild/).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace nvws
{
namespace navb
{
struct P3
{
    float x, y, z;
};
struct NTri  // the engine's NavMeshTriangle
{
    uint16_t v[3];
    uint16_t n[3];   // neighbour across edge e (v[e] to v[e + 1]): a triangle, 0xFFFF none, an EdgeExtra index if bit e
    uint32_t flags;
};
const uint16_t kNo = 0xFFFF;
const uint32_t kFlagRemoved = 0x20, kFlagClosedDoor = 0x1000;
struct EdgeExtra  // the engine's EdgeExtraInfo: a portal to a triangle of another navmesh
{
    int type;
    uint32_t mesh;  // the other navmesh's form id
    uint16_t tri;
};
struct DoorTri
{
    uint32_t door;  // the door reference's form id
    uint16_t tri;
};
struct Mesh
{
    uint32_t id = 0, cell = 0;
    int gx = 0, gy = 0;     // the cell's grid position
    bool interior = false;
    std::vector<P3> v;
    std::vector<NTri> t;
    std::vector<EdgeExtra> x;
    std::vector<DoorTri> closed;    // NavMeshClosedDoorInfo
    std::vector<DoorTri> teleport;  // load doors: their triangles keep their index
};
// A copy of a navmesh with the engine's own cuts undone is the file's again, as a rule. At Mojave Drive-in, where the game cuts
// without end, one of a few came out half undone: a triangle still marked removed, whole otherwise, and those beside it still
// linked to the cut's pieces, past the end of the list. No map could be made from it ("a link to nothing"), and the settlement
// had none for the rest of the session (24 Dec). A file's navmesh has neither, so both are put right here: how many were.
inline int Mend(Mesh& m)
{
    const size_t n = m.t.size();
    auto stale = [&](const NTri& t, int e) {
        return !(t.flags >> e & 1) && t.n[e] != kNo && (t.n[e] >= n || m.t[t.n[e]].flags & kFlagRemoved);
    };
    auto edge = [&](const NTri& t, uint16_t a, uint16_t b) {
        for (int e = 0; e < 3; ++e)
            if ((t.v[e] == a && t.v[(e + 1) % 3] == b) || (t.v[e] == b && t.v[(e + 1) % 3] == a))
                return e;
        return -1;
    };
    int mended = 0;
    for (bool again = true; again;)  // (one brought back may be what another was cut off from)
    {
        again = false;
        for (size_t i = 0; i < n; ++i)
            for (int e = 0; e < 3; ++e)
            {
                if (m.t[i].flags & kFlagRemoved || !stale(m.t[i], e))
                    continue;
                const uint16_t a = m.t[i].v[e], b = m.t[i].v[(e + 1) % 3];
                int with = -1, k = -1;
                for (size_t o = 0; o < n && with < 0; ++o)
                    if (o != i && (k = edge(m.t[o], a, b)) >= 0)
                        with = (int)o;
                if (with >= 0 && !(m.t[with].flags >> k & 1))
                {
                    again |= (m.t[with].flags & kFlagRemoved) != 0;
                    m.t[with].flags &= ~kFlagRemoved, m.t[with].n[k] = (uint16_t)i, m.t[i].n[e] = (uint16_t)with;
                }
                else
                    m.t[i].n[e] = kNo;
                ++mended;
            }
    }
    return mended;
}
enum DoorState
{
    kNoDoor,
    kDoorClosed,
    kDoorOpen,
};
struct Piece
{
    uint32_t ref = 0, base = 0;  // base: the low 24 bits
    float x = 0, y = 0, z = 0, yaw = 0;
    int door = kNoDoor;
};
struct Target  // a bed, a job, a stall (measuring only)
{
    std::string kind;
    uint32_t who, ref;
    float x, y, z;
};
struct World
{
    std::vector<Mesh> meshes;
    std::vector<Piece> pieces;
    std::vector<Target> targets;
};
// what a piece is made of, in its own space
struct Shapes
{
    std::map<uint32_t, std::vector<float>> boxes;  // boxes.txt: 6 floats a box
    std::map<uint32_t, std::vector<float>> walk;   // navmesh.txt: 9 floats a triangle
    std::map<uint32_t, std::vector<float>> cut;    // navcut.txt: 6 floats a box, what Fallout 4 cuts paths with
    std::set<uint32_t> soft;                       // walked through: crops (FLOR)
};

inline bool ReadFloats(const char* path, size_t per, std::map<uint32_t, std::vector<float>>& out)
{
    FILE* f = fopen(path, "r");
    if (!f)
        return false;
    char line[1024];
    while (fgets(line, sizeof line, f))
    {
        if (line[0] == '#')
            continue;
        char* p = line;
        uint32_t id = (uint32_t)strtoul(p, &p, 16) & 0xFFFFFFu;
        float v[9];
        size_t n = 0;
        for (; n < per; ++n)
        {
            char* q = p;
            v[n] = strtof(p, &q);
            if (q == p)
                break;
            p = q;
        }
        if (n == per)
            out[id].insert(out[id].end(), v, v + per);
    }
    fclose(f);
    return true;
}

// From pieces.tsv (columns by name) the crops, walked through; and a piece without a line in boxes.txt has its bounds
// from snap.txt
inline bool ReadPieces(const std::string& dir, Shapes& s)
{
    FILE* f = fopen((dir + "pieces.tsv").c_str(), "r");
    if (!f)
        return false;
    char line[4096];
    int type = -1;
    while (fgets(line, sizeof line, f))
    {
        std::vector<std::string> c(1);
        for (const char* p = line; *p && *p != '\n' && *p != '\r'; ++p)
            if (*p == '\t')
                c.emplace_back();
            else
                c.back() += *p;
        if (type < 0)
        {
            for (size_t i = 0; i < c.size(); ++i)
                type = c[i] == "type" ? (int)i : type;
            if (type < 0)
                break;
            continue;
        }
        const uint32_t id = (uint32_t)strtoul(c[0].c_str(), nullptr, 16) & 0xFFFFFFu;
        if (type < (int)c.size() && c[type] == "FLOR")
            s.soft.insert(id);
    }
    fclose(f);
    if (FILE* g = fopen((dir + "snap.txt").c_str(), "r"))
    {
        unsigned id;
        float b[6];
        while (fgets(line, sizeof line, g))
            if (sscanf(line, "%x @bounds %f %f %f %f %f %f", &id, &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 7 &&
                !s.boxes.count(id & 0xFFFFFFu))
                s.boxes[id & 0xFFFFFFu].assign(b, b + 6);
        fclose(g);
    }
    return true;
}

// everything, from Data\NVWorkshop (ending in a slash)
inline bool ReadShapes(const std::string& dir, Shapes& s)
{
    // the settlement's workbench (settlers_esp.py's 0xF2E2, or New Vegas's own WorkBench): no piece, and as solid as one. Its
    // record's bounds (FalloutNV.esm). 24 Dec: every way went through it, and a shopkeeper walked against it for minutes
    for (uint32_t bench : {0xF2E2u, 0x75005u})
        s.boxes[bench] = {-61.f, -18.f, 0.f, 49.f, 41.f, 82.f};
    ReadFloats((dir + "navcut.txt").c_str(), 6, s.cut);  // (72 pieces have some; without the file their collision does)
    return ReadFloats((dir + "boxes.txt").c_str(), 6, s.boxes) && ReadFloats((dir + "navmesh.txt").c_str(), 9, s.walk) &&
           ReadPieces(dir, s);
}

inline bool Save(const World& w, const char* path)
{
    FILE* f = fopen(path, "w");
    if (!f)
        return false;
    for (const Mesh& m : w.meshes)
    {
        fprintf(f, "MESH %08X %08X %d %d %d\n", m.id, m.cell, m.gx, m.gy, m.interior ? 1 : 0);
        for (const P3& p : m.v)
            fprintf(f, "V %.4f %.4f %.4f\n", p.x, p.y, p.z);
        for (const NTri& t : m.t)
            fprintf(f, "T %u %u %u %u %u %u %X\n", t.v[0], t.v[1], t.v[2], t.n[0], t.n[1], t.n[2], t.flags);
        for (const EdgeExtra& x : m.x)
            fprintf(f, "X %d %08X %u\n", x.type, x.mesh, x.tri);
        for (const DoorTri& d : m.closed)
            fprintf(f, "D %08X %u\n", d.door, d.tri);
        for (const DoorTri& d : m.teleport)
            fprintf(f, "L %08X %u\n", d.door, d.tri);
    }
    for (const Piece& p : w.pieces)
        fprintf(f, "PIECE %08X %06X %.4f %.4f %.4f %.6f %d\n", p.ref, p.base, p.x, p.y, p.z, p.yaw, p.door);
    for (const Target& t : w.targets)
        fprintf(f, "TARGET %s %08X %08X %.2f %.2f %.2f\n", t.kind.c_str(), t.who, t.ref, t.x, t.y, t.z);
    fclose(f);
    return true;
}

inline bool Load(World& w, const char* path)
{
    FILE* f = fopen(path, "r");
    if (!f)
        return false;
    char l[256], k[32];
    while (fgets(l, sizeof l, f))
    {
        unsigned a, b, c, d, e, g, h;
        float x, y, z, r;
        int i, j, n;
        if (sscanf(l, "MESH %x %x %d %d %d", &a, &b, &i, &j, &n) == 5)
        {
            w.meshes.emplace_back();
            Mesh& m = w.meshes.back();
            m.id = a, m.cell = b, m.gx = i, m.gy = j, m.interior = n != 0;
        }
        else if (sscanf(l, "V %f %f %f", &x, &y, &z) == 3)
            w.meshes.back().v.push_back({x, y, z});
        else if (sscanf(l, "T %u %u %u %u %u %u %x", &a, &b, &c, &d, &e, &g, &h) == 7)
            w.meshes.back().t.push_back({{(uint16_t)a, (uint16_t)b, (uint16_t)c}, {(uint16_t)d, (uint16_t)e, (uint16_t)g}, h});
        else if (sscanf(l, "X %d %x %u", &i, &a, &b) == 3)
            w.meshes.back().x.push_back({i, a, (uint16_t)b});
        else if (sscanf(l, "D %x %u", &a, &b) == 2)
            w.meshes.back().closed.push_back({a, (uint16_t)b});
        else if (sscanf(l, "L %x %u", &a, &b) == 2)
            w.meshes.back().teleport.push_back({a, (uint16_t)b});
        else if (sscanf(l, "PIECE %x %x %f %f %f %f %d", &a, &b, &x, &y, &z, &r, &i) == 7)
        {
            Piece p;
            p.ref = a, p.base = b, p.x = x, p.y = y, p.z = z, p.yaw = r, p.door = i;
            w.pieces.push_back(p);
        }
        else if (sscanf(l, "TARGET %31s %x %x %f %f %f", k, &a, &b, &x, &y, &z) == 6)
            w.targets.push_back({k, a, b, x, y, z});
    }
    fclose(f);
    return true;
}
}  // namespace navb
}  // namespace nvws
