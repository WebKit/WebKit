// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// TestDataAssetExtractor:
//   Copies test data packaged as assets under chromium_tests_root/ into the app's data
//   directory, where the native test data search looks for it. Used by the trace APKs.
//   The data is only copied again when the APK has been installed or updated since the
//   last copy

package com.android.angle.test;

import android.content.Context;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

public final class TestDataAssetExtractor
{
    private static final String TAG        = "NativeTest";
    private static final String ASSET_ROOT = "chromium_tests_root";
    // Holds the package's lastUpdateTime as of the last complete extraction
    private static final String STAMP_FILE = ASSET_ROOT + ".stamp";

    private TestDataAssetExtractor() {}

    // No-op for APKs without chromium_tests_root/ assets.
    public static void extract(Context context)
    {
        AssetManager assets = context.getAssets();
        File dataDir        = new File(context.getApplicationInfo().dataDir);
        File destRoot       = new File(dataDir, ASSET_ROOT);
        File stampFile      = new File(dataDir, STAMP_FILE);
        try
        {
            String[] rootChildren = assets.list(ASSET_ROOT);
            if (rootChildren == null || rootChildren.length == 0)
            {
                return;
            }

            String installStamp = Long.toString(context.getPackageManager()
                                                        .getPackageInfo(context.getPackageName(), 0)
                                                        .lastUpdateTime);
            if (installStamp.equals(readStamp(stampFile)))
            {
                Log.i(TAG, "Test assets already extracted");
                return;
            }

            extractDir(assets, ASSET_ROOT, destRoot);
            // Written last so that incomplete copies are redone next time
            Files.write(stampFile.toPath(), installStamp.getBytes(StandardCharsets.UTF_8));
        }
        catch (IOException | PackageManager.NameNotFoundException e)
        {
            Log.e(TAG, "Failed to extract test assets", e);
            throw new RuntimeException("Failed to extract test assets", e);
        }
    }

    // Returns an empty string if there is no stamp or it can't be read, so that the data is
    // copied again
    private static String readStamp(File stampFile)
    {
        try
        {
            return new String(Files.readAllBytes(stampFile.toPath()), StandardCharsets.UTF_8);
        }
        catch (IOException e)
        {
            return "";
        }
    }

    private static void extractDir(AssetManager assets, String assetPath, File dest)
            throws IOException
    {
        String[] children = assets.list(assetPath);
        if (children == null)
        {
            return;
        }

        for (String child : children)
        {
            String childAssetPath = assetPath + "/" + child;
            File childDest        = new File(dest, child);

            // AssetManager.list() returns an empty array for files.
            String[] grandChildren = assets.list(childAssetPath);
            if (grandChildren != null && grandChildren.length > 0)
            {
                extractDir(assets, childAssetPath, childDest);
            }
            else
            {
                extractFile(assets, childAssetPath, childDest);
            }
        }
    }

    private static void extractFile(AssetManager assets, String assetPath, File dest)
            throws IOException
    {
        File parent = dest.getParentFile();
        if (!parent.exists() && !parent.mkdirs())
        {
            throw new IOException("Could not create " + parent);
        }

        try (InputStream in = assets.open(assetPath); OutputStream out = new FileOutputStream(dest))
        {
            byte[] buffer = new byte[64 * 1024];
            int read;
            while ((read = in.read(buffer)) != -1)
            {
                out.write(buffer, 0, read);
            }
        }
        Log.i(TAG, "Extracted test asset " + assetPath);
    }
}
