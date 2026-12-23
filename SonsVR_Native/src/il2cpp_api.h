#pragma once

// The part of the IL2CPP runtime this mod needs, taken from the exports of GameAssembly.dll.

#include <windows.h>

#include <cstdint>
#include <initializer_list>
#include <string>

namespace sonsvr::il2cpp {

struct Domain;
struct Assembly;
struct Image;
struct Class;
struct Field;
struct Type;
struct Object;
struct String;
struct Array;

// Only the first member is used; it has been the first one in every version of the runtime.
struct MethodInfo {
    void* methodPointer;
};

// Binds the exports. Safe to call before the runtime has been initialised.
bool bind(HMODULE gameAssembly);

// Lookups. Each one logs what it could not find and returns null.
Class* findClass(const char* assembly, const char* nameSpace, const char* name);
Class* nestedClass(Class* outer, const char* name);
const MethodInfo* findMethod(Class* klass, const char* name, std::initializer_list<const char*> parameterTypes);
int fieldOffset(Class* klass, const char* name); // from the start of the object, or of the raw value
int valueSize(Class* klass);
bool enumValue(Class* klass, const char* name, int& out);
void* findIcall(const char* signature);

Object* newObject(Class* klass); // not constructed
uint32_t pin(Object* object);    // keeps an object alive across frames
std::string className(const Object* object);
std::string toUtf8(const String* text);
String* newString(const char* text);
Object* typeObject(Class* klass); // System.Type, kept alive for the whole session
void setReference(Object* owner, int offset, Object* value); // a field that holds an object

inline int arrayLength(const Array* array) {
    return *reinterpret_cast<const int*>(reinterpret_cast<const uint8_t*>(array) + 0x18);
}
inline Object* arrayItem(const Array* array, int index) {
    return reinterpret_cast<Object* const*>(reinterpret_cast<const uint8_t*>(array) + 0x20)[index];
}

// Holds an object for longer than one frame. The collector does not look inside this library, so a plain
// pointer would not keep the object from being freed.
class Ref {
public:
    Ref() = default;
    ~Ref() = default; // only used for objects with static lifetime, when the runtime is already gone
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;

    void set(Object* object);
    Object* get() const { return object_; }

private:
    Object* object_ = nullptr;
    uint32_t handle_ = 0;
};

// A managed method called straight through its native pointer, without going through reflection.
template <class Signature>
struct Method;

template <class R, class... Args>
struct Method<R(Args...)> {
    const MethodInfo* info = nullptr;

    explicit operator bool() const { return info != nullptr; }
    void* address() const { return info->methodPointer; }

    R operator()(Args... args) const {
        using Function = R (*)(Args..., const MethodInfo*);
        return reinterpret_cast<Function>(info->methodPointer)(args..., info);
    }
};

} // namespace sonsvr::il2cpp
