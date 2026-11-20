// qDonkey: the Qt side of the closed-app finish check, in process ":check" (manifest) next to
// CheckJob. Qt runs main() with "-check" (meta-data android.app.arguments), which must create a
// QAndroidService (Qt's onCreate waits for it); when CheckJob unbinds it, Qt's onDestroy ends
// the process.
package org.emuleqt.qdonkey;

import org.qtproject.qt.android.bindings.QtService;

public class CheckService extends QtService {
}
