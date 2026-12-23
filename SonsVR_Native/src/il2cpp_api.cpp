#include "il2cpp_api.h"

#include "log.h"

namespace sonsvr::il2cpp {

namespace {

#define IL2CPP_EXPORTS(X)                                                                          \
    X(Domain*, il2cpp_domain_get, ())                                                              \
    X(const Assembly*, il2cpp_domain_assembly_open, (Domain*, const char*))                        \
    X(const Image*, il2cpp_assembly_get_image, (const Assembly*))                                  \
    X(Class*, il2cpp_class_from_name, (const Image*, const char*, const char*))                    \
    X(Class*, il2cpp_class_get_nested_types, (Class*, void**))                                     \
    X(const MethodInfo*, il2cpp_class_get_methods, (Class*, void**))                               \
    X(const char*, il2cpp_method_get_name, (const MethodInfo*))                                    \
    X(uint32_t, il2cpp_method_get_param_count, (const MethodInfo*))                                \
    X(const Type*, il2cpp_method_get_param, (const MethodInfo*, uint32_t))                         \
    X(char*, il2cpp_type_get_name, (const Type*))                                                  \
    X(void, il2cpp_free, (void*))                                                                  \
    X(Field*, il2cpp_class_get_field_from_name, (Class*, const char*))                             \
    X(size_t, il2cpp_field_get_offset, (Field*))                                                   \
    X(void, il2cpp_field_static_get_value, (Field*, void*))                                        \
    X(int32_t, il2cpp_class_value_size, (Class*, uint32_t*))                                       \
    X(bool, il2cpp_class_is_valuetype, (const Class*))                                             \
    X(const char*, il2cpp_class_get_name, (Class*))                                                \
    X(void*, il2cpp_resolve_icall, (const char*))                                                  \
    X(Object*, il2cpp_object_new, (const Class*))                                                  \
    X(uint32_t, il2cpp_gchandle_new, (Object*, bool))                                              \
    X(void, il2cpp_gchandle_free, (uint32_t))                                                      \
    X(const Type*, il2cpp_class_get_type, (Class*))                                                \
    X(Object*, il2cpp_type_get_object, (const Type*))                                              \
    X(String*, il2cpp_string_new, (const char*))                                                   \
    X(void, il2cpp_gc_wbarrier_set_field, (Object*, void**, void*))                                \
    X(const wchar_t*, il2cpp_string_chars, (const String*))                                        \
    X(int32_t, il2cpp_string_length, (const String*))

#define DECLARE(result, name, args) result(*name) args = nullptr;
IL2CPP_EXPORTS(DECLARE)
#undef DECLARE

constexpr int kObjectHeader = 0x10;

bool sameParameters(const MethodInfo* method, std::initializer_list<const char*> expected) {
    if (il2cpp_method_get_param_count(method) != expected.size()) {
        return false;
    }
    uint32_t index = 0;
    for (const char* wanted : expected) {
        char* actual = il2cpp_type_get_name(il2cpp_method_get_param(method, index++));
        const bool same = strcmp(actual, wanted) == 0;
        il2cpp_free(actual);
        if (!same) {
            return false;
        }
    }
    return true;
}

} // namespace

bool bind(HMODULE gameAssembly) {
    bool complete = true;
#define BIND(result, name, args)                                                                   \
    name = reinterpret_cast<decltype(name)>(GetProcAddress(gameAssembly, #name));                  \
    if (name == nullptr) {                                                                         \
        LOG_ERROR("GameAssembly.dll does not export %s", #name);                                   \
        complete = false;                                                                          \
    }
    IL2CPP_EXPORTS(BIND)
#undef BIND
    return complete;
}

Class* findClass(const char* assembly, const char* nameSpace, const char* name) {
    const Assembly* loaded = il2cpp_domain_assembly_open(il2cpp_domain_get(), assembly);
    if (loaded == nullptr) {
        LOG_ERROR("Assembly '%s' not found", assembly);
        return nullptr;
    }
    Class* klass = il2cpp_class_from_name(il2cpp_assembly_get_image(loaded), nameSpace, name);
    if (klass == nullptr) {
        LOG_ERROR("Class '%s.%s' not found in '%s'", nameSpace, name, assembly);
    }
    return klass;
}

Class* nestedClass(Class* outer, const char* name) {
    void* iterator = nullptr;
    while (Class* klass = outer != nullptr ? il2cpp_class_get_nested_types(outer, &iterator) : nullptr) {
        if (strcmp(il2cpp_class_get_name(klass), name) == 0) {
            return klass;
        }
    }
    LOG_ERROR("Nested class '%s' not found", name);
    return nullptr;
}

const MethodInfo* findMethod(Class* klass, const char* name, std::initializer_list<const char*> parameterTypes) {
    if (klass == nullptr) {
        return nullptr;
    }
    void* iterator = nullptr;
    while (const MethodInfo* method = il2cpp_class_get_methods(klass, &iterator)) {
        if (strcmp(il2cpp_method_get_name(method), name) == 0 && sameParameters(method, parameterTypes)) {
            if (method->methodPointer != nullptr) {
                return method;
            }
            LOG_ERROR("Method '%s.%s' has no code in this build", il2cpp_class_get_name(klass), name);
            return nullptr;
        }
    }

    LOG_ERROR("Method '%s.%s' with %zu matching parameters not found. Candidates:", il2cpp_class_get_name(klass),
              name, parameterTypes.size());
    iterator = nullptr;
    while (const MethodInfo* method = il2cpp_class_get_methods(klass, &iterator)) {
        if (strcmp(il2cpp_method_get_name(method), name) != 0) {
            continue;
        }
        std::string signature;
        for (uint32_t i = 0; i < il2cpp_method_get_param_count(method); ++i) {
            char* type = il2cpp_type_get_name(il2cpp_method_get_param(method, i));
            signature += (i != 0 ? ", " : "") + std::string(type);
            il2cpp_free(type);
        }
        LOG_ERROR("    %s(%s)", name, signature.c_str());
    }
    return nullptr;
}

int fieldOffset(Class* klass, const char* name) {
    if (klass == nullptr) {
        return -1;
    }
    Field* field = il2cpp_class_get_field_from_name(klass, name);
    if (field == nullptr) {
        LOG_ERROR("Field '%s.%s' not found", il2cpp_class_get_name(klass), name);
        return -1;
    }
    // The runtime always counts from a boxed object, even for types that are used unboxed.
    const int offset = static_cast<int>(il2cpp_field_get_offset(field));
    return il2cpp_class_is_valuetype(klass) ? offset - kObjectHeader : offset;
}

int valueSize(Class* klass) {
    return klass != nullptr ? il2cpp_class_value_size(klass, nullptr) : -1;
}

bool enumValue(Class* klass, const char* name, int& out) {
    Field* field = klass != nullptr ? il2cpp_class_get_field_from_name(klass, name) : nullptr;
    if (field == nullptr || valueSize(klass) != sizeof(int)) {
        LOG_ERROR("Value '%s' not found", name);
        return false;
    }
    il2cpp_field_static_get_value(field, &out);
    return true;
}

void* findIcall(const char* signature) {
    void* function = il2cpp_resolve_icall(signature);
    if (function == nullptr) {
        LOG_ERROR("Engine function '%s' not found", signature);
    }
    return function;
}

Object* newObject(Class* klass) {
    return il2cpp_object_new(klass);
}

uint32_t pin(Object* object) {
    return il2cpp_gchandle_new(object, false);
}

String* newString(const char* text) {
    return il2cpp_string_new(text);
}

Object* typeObject(Class* klass) {
    if (klass == nullptr) {
        return nullptr;
    }
    Object* type = il2cpp_type_get_object(il2cpp_class_get_type(klass));
    pin(type);
    return type;
}

void setReference(Object* owner, int offset, Object* value) {
    il2cpp_gc_wbarrier_set_field(owner, reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(owner) + offset), value);
}

void Ref::set(Object* object) {
    if (object == object_) {
        return;
    }
    if (handle_ != 0) {
        il2cpp_gchandle_free(handle_);
    }
    object_ = object;
    handle_ = object != nullptr ? pin(object) : 0;
}

std::string className(const Object* object) {
    return il2cpp_class_get_name(*reinterpret_cast<Class* const*>(object)); // an object starts with its class
}

std::string toUtf8(const String* text) {
    if (text == nullptr) {
        return {};
    }
    const wchar_t* characters = il2cpp_string_chars(text);
    const int count = il2cpp_string_length(text);
    const int size = WideCharToMultiByte(CP_UTF8, 0, characters, count, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, characters, count, out.data(), size, nullptr, nullptr);
    return out;
}

} // namespace sonsvr::il2cpp
