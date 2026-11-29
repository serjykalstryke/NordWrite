#include "projects.h"
#include "database.h"
#include <base/strings.h>
#include <base/uuid.h>
#include <algorithm>
#include <set>

namespace nordwrite {
namespace {
const std::vector<Module> catalogue{
    {"writings","Writings",true}, {"outline","Outline",false}, {"characters","Characters",false},
    {"locations","Locations",false}, {"world","Worldbuilding",false}, {"timeline","Timeline",false},
    {"research","Research",false}, {"notes","Notes",true}, {"drafts","Drafts",false},
    {"collections","Collections",false}, {"inspiration","Inspiration",false}, {"sources","Sources",false}
};
void validateLabel(const std::string& label) {
    if (nord::base::strings::trimmed(label).empty() || label.size() > 800)
        throw std::runtime_error("Use a name between 1 and 200 characters.");
}
}

std::vector<std::string> Projects::kinds() {
    return {"Novel", "Short fiction", "Poetry", "Nonfiction", "Essays", "Freeform"};
}

std::vector<Module> Projects::preset(const std::string& kind) {
    auto result = catalogue;
    auto types = kinds();
    if (std::find(types.begin(), types.end(), kind) == types.end())
        throw std::runtime_error("Choose a project type.");
    const bool narrative = kind == "Novel" || kind == "Short fiction";
    if (narrative || kind == "Nonfiction") result.front().title = "Manuscript";
    if (kind == "Poetry") result.front().title = "Poems";
    for (auto& m : result) {
        if (m.key == "outline") m.visible = narrative || kind == "Nonfiction" || kind == "Essays";
        if (m.key == "characters" || m.key == "locations") m.visible = narrative;
        if (m.key == "research") m.visible = kind == "Nonfiction" || kind == "Essays" || kind == "Novel";
        if (m.key == "world" || m.key == "timeline") m.visible = kind == "Novel";
        if (m.key == "drafts") m.visible = narrative || kind == "Poetry" || kind == "Nonfiction";
        if (m.key == "sources") m.visible = kind == "Nonfiction" || kind == "Essays";
        if (m.key == "collections" || m.key == "inspiration") m.visible = kind == "Poetry";
    }
    return result;
}

Projects::Projects(Library& library) : library_(library), db_(library.db_.get()) {
    Transaction tx(db_);
    execute(db_, "INSERT OR IGNORE INTO projects VALUES('inbox','My writing','Freeform')");
    if (modules("inbox").empty()) writeModules("inbox", preset("Freeform"));

    execute(db_, R"SQL(
        CREATE TABLE IF NOT EXISTS nord_write_migrations(
            name TEXT PRIMARY KEY
        );

        UPDATE view_styles
        SET font = 'Lora'
        WHERE font = 'Liberation Serif'
        AND NOT EXISTS (
            SELECT 1 FROM nord_write_migrations
            WHERE name = 'lora_default_v1'
        );

        INSERT OR IGNORE INTO nord_write_migrations
        VALUES('lora_default_v1');
    )SQL");

    tx.commit();
}

std::vector<Project> Projects::list() const {
    Statement q(db_, R"SQL(
        SELECT p.id,p.title,p.kind,
               coalesce(a.icon,''),
               coalesce(a.accent,'system')
        FROM projects p
        LEFT JOIN project_appearance a ON a.project=p.id
        ORDER BY p.id <> 'inbox',p.title COLLATE NOCASE,p.id
    )SQL");
    std::vector<Project> result;
    while (q.next()) result.push_back({
        q.text(0), q.text(1), q.text(2),
        {q.text(3), q.text(4)}
    });
    return result;
}

std::vector<Module> Projects::modules(const std::string& project) const {
    Statement q(db_, "SELECT key,title,visible FROM project_modules WHERE project=? ORDER BY position,key");
    q.bind(1,project);
    std::vector<Module> result;
    while (q.next()) result.push_back({q.text(0),q.text(1),q.number(2)!=0});
    return result;
}

void Projects::writeModules(const std::string& project, const std::vector<Module>& modules) {
    if (modules.size() != catalogue.size() || std::none_of(modules.begin(), modules.end(), [](auto& m){return m.visible;}))
        throw std::runtime_error("Keep at least one module visible.");
    std::set<std::string> keys;
    long long index = 0;
    for (const auto& module : modules) {
        if (!keys.insert(module.key).second ||
            std::none_of(catalogue.begin(), catalogue.end(), [&](auto& m){return m.key==module.key;}))
            throw std::runtime_error("Unknown or repeated module.");
        validateLabel(module.title);
        Statement q(db_, R"SQL(INSERT INTO project_modules VALUES(?,?,?,?,?)
            ON CONFLICT(project,key) DO UPDATE SET title=excluded.title,visible=excluded.visible,position=excluded.position)SQL");
        q.bind(1,project); q.bind(2,module.key); q.bind(3,module.title);
        q.bind(4,static_cast<long long>(module.visible)); q.bind(5,index++); q.next();
    }
}

Project Projects::create(
    const std::string& title,
    const std::string& kind,
    const std::vector<Module>& modules,
    const ProjectAppearance& appearance)
{
    validateLabel(title);
    auto types = kinds();
    if (std::find(types.begin(), types.end(), kind) == types.end()) throw std::runtime_error("Unknown project type.");
    Transaction tx(db_);
    Project project{nord::base::Uuid::generate().toString(), std::string(nord::base::strings::trimmed(title)), kind};
    Statement q(db_, "INSERT INTO projects VALUES(?,?,?)");
    q.bind(1,project.id); q.bind(2,project.title); q.bind(3,project.kind); q.next();
    writeModules(project.id, modules);
    writeAppearance(project.id, appearance);
    project.appearance = appearance;
    tx.commit();
    return project;
}

void Projects::writeAppearance(
    const std::string& project,
    const ProjectAppearance& appearance)
{
    static const std::set<std::string> accents{
        "system", "boreal", "arctic", "tundra"
    };

    if (!accents.contains(appearance.accent))
        throw std::runtime_error("Unknown project accent.");

    if (appearance.icon.size() > 80 ||
        appearance.icon.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyz"
            "0123456789-") != std::string::npos)
        throw std::runtime_error("Invalid project icon.");

    Statement q(db_, R"SQL(
        INSERT INTO project_appearance(project,icon,accent)
        VALUES(?,?,?)
        ON CONFLICT(project) DO UPDATE SET
            icon=excluded.icon,
            accent=excluded.accent
    )SQL");

    q.bind(1, project);
    q.bind(2, appearance.icon);
    q.bind(3, appearance.accent);
    q.next();
}

void Projects::setAppearance(
    const std::string& project,
    const ProjectAppearance& appearance)
{
    Transaction tx(db_);
    writeAppearance(project, appearance);
    tx.commit();
}

void Projects::update(
    const std::string& project,
    const std::string& title,
    const std::vector<Module>& modules,
    const ProjectAppearance& appearance)
{
    validateLabel(title);

    Transaction tx(db_);

    Statement q(db_,
        "UPDATE projects SET title=? WHERE id=?");

    q.bind(1, std::string(
        nord::base::strings::trimmed(title)));

    q.bind(2, project);
    q.next();

    writeModules(project, modules);
    writeAppearance(project, appearance);

    tx.commit();
}

void Projects::configure(const std::string& project, const std::vector<Module>& modules) {
    Transaction tx(db_);
    writeModules(project, modules);
    tx.commit();
}

std::vector<Entry> Projects::writings(const std::string& project, const std::string& module) const {
    // Older and newly downloaded drafts are immediately available in My writing.
    Statement q(db_, R"SQL(SELECT d.id,d.title,l.draft_id IS NOT NULL FROM visible_drafts d
        LEFT JOIN placements p ON p.draft=d.id LEFT JOIN cloud_links l ON l.draft_id=d.id
        WHERE coalesce(p.project,'inbox')=? AND coalesce(p.module,'writings')=?
        ORDER BY p.position IS NULL,p.position,d.updated_at DESC,d.id)SQL");
    q.bind(1,project); q.bind(2,module);
    std::vector<Entry> result;
    while (q.next()) result.push_back({q.text(0),q.text(1),q.number(2)!=0});
    return result;
}

WritingPlace Projects::locate(const std::string& draft) const {
    Statement q(db_, R"SQL(SELECT coalesce(p.project,'inbox'),coalesce(p.module,'writings')
        FROM visible_drafts d LEFT JOIN placements p ON p.draft=d.id WHERE d.id=?)SQL");
    q.bind(1,draft);
    if (!q.next()) throw HiddenDraft("This writing is unavailable in the active account.");
    return {q.text(0),q.text(1)};
}

void Projects::place(const std::string& draft, const std::string& project, const std::string& module) {
    Statement q(db_, R"SQL(INSERT INTO placements(draft,project,module,position)
        SELECT ?,?,?,coalesce(max(position),-1)+1 FROM placements WHERE project=? AND module=?
        ON CONFLICT(draft) DO UPDATE SET project=excluded.project,module=excluded.module,position=excluded.position)SQL");
    q.bind(1,draft); q.bind(2,project); q.bind(3,module); q.bind(4,project); q.bind(5,module); q.next();
}

Draft Projects::createWriting(const std::string& project, const std::string& module,
                              const std::string& title, const std::string& body) {
    Transaction tx(db_);
    Draft result = library_.create(title,body);
    place(result.id,project,module);
    tx.commit();
    return result;
}

void Projects::relocateWriting(const std::string& draft, const std::string& project, const std::string& module) {
    Transaction tx(db_);
    locate(draft);
    place(draft,project,module);
    tx.commit();
}

void Projects::moveWriting(const std::string& draft, int delta) {
    if (delta != -1 && delta != 1) throw std::runtime_error("Choose up or down.");
    Transaction tx(db_);
    const auto where = locate(draft);
    auto items = writings(where.project,where.module);
    auto current = std::find_if(items.begin(),items.end(),[&](auto& item){return item.id==draft;});
    if (current != items.end() && (delta < 0 ? current != items.begin() : current+1 != items.end())) {
        std::iter_swap(current,current+delta);
        // Materialize the order of legacy/incoming documents on the first explicit reorder.
        long long index = 0;
        for (const auto& item : items) {
            Statement q(db_, R"SQL(INSERT INTO placements VALUES(?,?,?,?) ON CONFLICT(draft)
                DO UPDATE SET position=excluded.position)SQL");
            q.bind(1,item.id); q.bind(2,where.project); q.bind(3,where.module); q.bind(4,index++); q.next();
        }
    }
    tx.commit();
}

ViewStyle Projects::viewStyle(const std::string& draft) const {
    Statement q(db_, R"SQL(
        SELECT s.font, s.size, s.alignment,
               coalesce(t.line_spacing, 135),
               coalesce(t.paragraph_spacing, 0)
        FROM view_styles s
        JOIN visible_drafts d ON s.draft=d.id
        LEFT JOIN view_typography t ON t.draft=d.id
        WHERE d.id=?
    )SQL");
    q.bind(1,draft);
    if (!q.next()) return {};
    return {
        q.text(0),
        static_cast<int>(q.number(1)),
        static_cast<int>(q.number(2)),
        static_cast<int>(q.number(3)),
        static_cast<int>(q.number(4))
    };
}

void Projects::setViewStyle(const std::string& draft, const ViewStyle& style) {
    if (style.size < 8 || style.size > 96 ||
        style.alignment < 0 || style.alignment > 2 ||
        style.lineSpacing < 100 ||
        style.lineSpacing > 300 ||
        style.paragraphSpacing < 0 ||
        style.paragraphSpacing > 200)
        throw std::runtime_error("Unsupported writing view setting.");
    Transaction tx(db_);
    locate(draft);
    Statement q(db_, R"SQL(INSERT INTO view_styles VALUES(?,?,?,?) ON CONFLICT(draft)
        DO UPDATE SET font=excluded.font,size=excluded.size,alignment=excluded.alignment)SQL");
    q.bind(1,draft);
    q.bind(2,style.font);
    q.bind(3,style.size);
    q.bind(4,style.alignment);
    q.next();

    Statement typography(db_, R"SQL(
        INSERT INTO view_typography
            (draft,line_spacing,paragraph_spacing)
        VALUES(?,?,?)
        ON CONFLICT(draft) DO UPDATE SET
            line_spacing=excluded.line_spacing,
            paragraph_spacing=excluded.paragraph_spacing
    )SQL");

    typography.bind(1,draft);
    typography.bind(2,style.lineSpacing);
    typography.bind(3,style.paragraphSpacing);
    typography.next();

    tx.commit();
}
} // namespace nordwrite
