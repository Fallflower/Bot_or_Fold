#include "guiPresentation.h"

#include <clocale>
#include <cstdlib>
#include <string>

#if defined(__ANDROID__)
#include <SDL_locale.h>
#include <SDL_system.h>
#include <jni.h>
#endif

namespace holdem::gui {

namespace {

std::string languageFromEnvironment() {
    for (const char* key : {"LC_ALL", "LC_MESSAGES", "LANG", "LANGUAGE"}) {
        const char* value = std::getenv(key);
        if (value == nullptr || *value == '\0') continue;
        std::string language(value);
        for (char& ch : language) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        if (language.rfind("zh", 0) == 0
            || language.find("chinese") != std::string::npos) {
            return "zh";
        }
        if (language.rfind("en", 0) == 0) return "en";
    }
    return {};
}

} // namespace

std::string systemLanguageCode() {
#if defined(__ANDROID__)
    if (JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv())) {
        jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
        if (activity != nullptr) {
            jclass activityClass = env->GetObjectClass(activity);
            if (activityClass != nullptr) {
                jmethodID method = env->GetMethodID(
                    activityClass, "systemLanguage", "()Ljava/lang/String;");
                if (method != nullptr && !env->ExceptionCheck()) {
                    jstring value = static_cast<jstring>(
                        env->CallObjectMethod(activity, method));
                    if (!env->ExceptionCheck() && value != nullptr) {
                        const char* text = env->GetStringUTFChars(value, nullptr);
                        std::string language = text != nullptr ? text : "";
                        if (text != nullptr) env->ReleaseStringUTFChars(value, text);
                        env->DeleteLocalRef(value);
                        env->DeleteLocalRef(activityClass);
                        env->DeleteLocalRef(activity);
                        if (language.rfind("zh", 0) == 0) return "zh";
                        if (language.rfind("en", 0) == 0) return "en";
                    } else {
                        env->ExceptionClear();
                    }
                } else {
                    env->ExceptionClear();
                }
                env->DeleteLocalRef(activityClass);
            }
            env->DeleteLocalRef(activity);
        }
    }
    if (SDL_Locale* locales = SDL_GetPreferredLocales()) {
        std::string result;
        for (SDL_Locale* locale = locales; locale->language != nullptr; ++locale) {
            std::string language(locale->language);
            for (char& ch : language) {
                if (ch >= 'A' && ch <= 'Z') {
                    ch = static_cast<char>(ch - 'A' + 'a');
                }
            }
            if (language.rfind("zh", 0) == 0) {
                result = "zh";
                break;
            }
            if (result.empty() && language.rfind("en", 0) == 0) {
                result = "en";
            }
        }
        SDL_free(locales);
        if (!result.empty()) return result;
    }
#endif
    if (const std::string value = languageFromEnvironment(); !value.empty()) {
        return value;
    }
    if (const char* locale = std::setlocale(LC_ALL, nullptr)) {
        const std::string name(locale);
        if (name.find("zh") != std::string::npos
            || name.find("Chinese") != std::string::npos) {
            return "zh";
        }
    }
    return "en";
}

void requestPresentation(Presentation presentation, int preferredWidth, int preferredHeight) {
    (void)preferredWidth;
    (void)preferredHeight;

#if defined(__ANDROID__)
    JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (env == nullptr || activity == nullptr) {
        return;
    }

    jclass activityClass = env->GetObjectClass(activity);
    if (activityClass == nullptr) {
        env->DeleteLocalRef(activity);
        return;
    }

    jmethodID method = env->GetMethodID(activityClass, "requestGamePresentation", "(Z)V");
    if (method != nullptr && !env->ExceptionCheck()) {
        env->CallVoidMethod(activity, method, presentation == Presentation::Game ? JNI_TRUE : JNI_FALSE);
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }

    env->DeleteLocalRef(activityClass);
    env->DeleteLocalRef(activity);
#else
    (void)presentation;
#endif
}

} // namespace holdem::gui
