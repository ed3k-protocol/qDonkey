#pragma once

/// @file QmlInstance.h
/// @brief One C++-owned object per class handed to QML as a singleton (QML_SINGLETON's
///        create() factory). main() sets the instance before the engine loads.

#include <QJSEngine>

#include <type_traits>

class QQmlEngine;

namespace qdonkey {

template <class T>
struct QmlInstance {
    static inline T* s_instance = nullptr;

    static T* create(QQmlEngine*, QJSEngine*)
    {
        Q_ASSERT(s_instance);
        QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
        return s_instance;
    }

protected:
    // Qt prefers a default constructor over create(): QML would get a second object of its own
    QmlInstance() { static_assert(!std::is_default_constructible_v<T>, "give the constructor a required argument"); }
};

} // namespace qdonkey
