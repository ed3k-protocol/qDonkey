#pragma once

/// @file QmlInstance.h
/// @brief One C++-owned object per class handed to QML as a singleton (QML_SINGLETON's
///        create() factory). main() sets the instance before the engine loads.

#include <QJSEngine>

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
};

} // namespace qdonkey
