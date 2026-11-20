// qDonkey: secrets (core tokens, pair secrets, the node key seed) sealed with an AES key that
// never leaves the AndroidKeyStore; the sealed text goes to QSettings (Platform.cpp).
package org.emuleqt.qdonkey;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import android.util.Log;

import java.security.KeyStore;

import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

public final class SecretBox {
    private static final String TAG = "qDonkey";
    private static final String STORE = "AndroidKeyStore";
    private static final String ALIAS = "qdonkey-secrets";
    private static final String MODE = "AES/GCM/NoPadding";

    private SecretBox() {}

    /// base64(iv | ciphertext+tag), null on failure
    public static synchronized String seal(byte[] plain) {
        try {
            Cipher c = Cipher.getInstance(MODE);
            c.init(Cipher.ENCRYPT_MODE, key());
            byte[] iv = c.getIV();
            byte[] ct = c.doFinal(plain);
            byte[] out = new byte[1 + iv.length + ct.length];
            out[0] = (byte) iv.length;
            System.arraycopy(iv, 0, out, 1, iv.length);
            System.arraycopy(ct, 0, out, 1 + iv.length, ct.length);
            return Base64.encodeToString(out, Base64.NO_WRAP);
        } catch (Exception e) {
            Log.w(TAG, "SecretBox.seal: " + e.getClass().getSimpleName());
            return null;
        }
    }

    /// null on failure (key gone after a restore, tampered text)
    public static synchronized byte[] open(String sealed) {
        try {
            byte[] in = Base64.decode(sealed, Base64.NO_WRAP);
            int ivLen = in[0];
            if (ivLen <= 0 || in.length < 1 + ivLen)
                return null;
            Cipher c = Cipher.getInstance(MODE);
            c.init(Cipher.DECRYPT_MODE, key(), new GCMParameterSpec(128, in, 1, ivLen));
            return c.doFinal(in, 1 + ivLen, in.length - 1 - ivLen);
        } catch (Exception e) {
            Log.w(TAG, "SecretBox.open: " + e.getClass().getSimpleName());
            return null;
        }
    }

    private static SecretKey key() throws Exception {
        KeyStore ks = KeyStore.getInstance(STORE);
        ks.load(null);
        if (ks.containsAlias(ALIAS))
            return ((KeyStore.SecretKeyEntry) ks.getEntry(ALIAS, null)).getSecretKey();
        KeyGenerator g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, STORE);
        g.init(new KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build());
        return g.generateKey();
    }
}
