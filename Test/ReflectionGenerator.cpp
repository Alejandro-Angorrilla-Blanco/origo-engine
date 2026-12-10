#include "Origo/Core/ReflectionGenerator.h"

#include <cstdio>
#include <string>

static int g_fail = 0;

#define CHECK(cond) \
    do { if (!(cond)) { std::printf("FAIL l.%d: %s\n", __LINE__, #cond); ++g_fail; } } while (0)

static GeneratorResult Gen(const std::string& path, const std::string& text)
{
    return GenerateRegistration({SourceFile{path, text}});
}

static bool Has(const std::string& hay, const std::string& needle)
{
    return hay.find(needle) != std::string::npos;
}

static int Count(const std::string& hay, const std::string& needle)
{
    int n = 0;
    for (size_t pos = hay.find(needle); pos != std::string::npos;
         pos = hay.find(needle, pos + needle.size()))
        ++n;
    return n;
}

int main()
{
    // 1. El caso del usuario: solo lo marcado se registra
    {
        const auto r = Gen("Health.h", R"cpp(
struct Health : Data
{
    [[expose]] int hp = 100;
    [[expose]] float speed = 1.5f;
    bool alive = true;
    [[expose]] std::string label = "x";
};
)cpp");
        CHECK(r.Ok());
        CHECK(Has(r.code, "#include \"Health.h\""));
        CHECK(Has(r.code, "reg.Add<Health>(\"Health\");"));
        CHECK(Has(r.code, "reg.Prop<Health>(\"Health\", \"hp\", &Health::hp);"));
        CHECK(Has(r.code, "reg.Prop<Health>(\"Health\", \"speed\", &Health::speed);"));
        CHECK(Has(r.code, "reg.Prop<Health>(\"Health\", \"label\", &Health::label);"));
        CHECK(!Has(r.code, "alive"));
        CHECK(Count(r.code, "reg.Prop") == 3);
        CHECK(Has(r.code, "OrigoRegister"));
    }

    // 2. Comentarios y literales no cuentan; espacios dentro de [[ ]] valen
    {
        const auto r = Gen("A.h", R"cpp(
// [[expose]] int fake1;
/* [[expose]] int fake2; */
struct A : Data
{
    const char* text = "[[expose]] int fake3;";
    [[ expose ]] int real = 1;
};
)cpp");
        CHECK(r.Ok());
        CHECK(Count(r.code, "reg.Prop") == 1);
        CHECK(Has(r.code, "&A::real"));
        CHECK(!Has(r.code, "fake"));
    }

    // 3. Namespace y herencia indirecta, con public:
    {
        const auto r = Gen("Game/Player.h", R"cpp(
namespace Game
{
    struct Base : Behavior {};

    class Player : public Base
    {
    public:
        [[expose]] int hp = 10;
    };
}
)cpp");
        CHECK(r.Ok());
        CHECK(Has(r.code, "reg.Add<Game::Base>(\"Game::Base\");"));
        CHECK(Has(r.code, "reg.Add<Game::Player>(\"Game::Player\");"));
        CHECK(Has(r.code, "&Game::Player::hp"));
        CHECK(Has(r.code, "#include \"Game/Player.h\""));
    }

    // 4. Miembro privado expuesto: error y sin código
    {
        const auto r = Gen("P.h", R"cpp(
class P : public Data
{
    [[expose]] int secret = 1;
};
)cpp");
        CHECK(!r.Ok());
        CHECK(r.code.empty());
        CHECK(!r.errors.empty() && Has(r.errors[0], "público"));
    }

    // 5. Tipo no soportado
    {
        const auto r = Gen("V.h", R"cpp(
struct V : Data
{
    [[expose]] std::vector<int> items;
};
)cpp");
        CHECK(!r.Ok());
        CHECK(!r.errors.empty() && Has(r.errors[0], "tipo no soportado"));
    }

    // 6. [[expose]] fuera de un componente
    {
        const auto r = Gen("Plain.h", R"cpp(
struct Plain
{
    [[expose]] int x = 0;
};
)cpp");
        CHECK(!r.Ok());
        CHECK(!r.errors.empty() && Has(r.errors[0], "no es un componente"));
    }

    // 7. [[expose]] en una función
    {
        const auto r = Gen("M.h", R"cpp(
struct M : Data
{
    [[expose]] void F() {}
};
)cpp");
        CHECK(!r.Ok());
        CHECK(!r.errors.empty() && Has(r.errors[0], "miembros de datos"));
    }

    // 8. enum class, forward declaration, friend y otros atributos no confunden
    {
        const auto r = Gen("C.h", R"cpp(
enum class Mode : int { A, B };
class Fwd;

struct C : Data
{
    friend class Fwd;
    [[expose]] int x = 0;
    [[nodiscard]] int Get() const { return x; }
};
)cpp");
        CHECK(r.Ok());
        CHECK(Has(r.code, "reg.Add<C>(\"C\");"));
        CHECK(!Has(r.code, "Mode"));
        CHECK(Count(r.code, "reg.Prop") == 1);
    }

    // 9. Sin componentes: genera una función vacía válida
    {
        const auto r = Gen("Empty.h", "struct Nada {};");
        CHECK(r.Ok());
        CHECK(Has(r.code, "OrigoRegister"));
        CHECK(!Has(r.code, "reg.Add"));
    }

    if (g_fail == 0)
        std::puts("PASS: generador de reflexión");
    return g_fail == 0 ? 0 : 1;
}