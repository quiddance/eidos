package dev.eidos.test;
import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.os.Bundle;
import android.widget.EditText;
import android.widget.Switch;
import android.widget.TextView;

public final class BindingsInstrumentation extends Instrumentation {
    @Override public void onCreate(Bundle arguments) { super.onCreate(arguments); start(); }
    @Override public void onStart() {
        Bundle result = new Bundle();
        try {
            Intent intent = new Intent().setClassName(getTargetContext().getPackageName(), "dev.eidos.EidosHost").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            Activity activity = startActivitySync(intent);
            waitForIdleSync();
            runOnMainSync(() -> {
                EditText input = activity.findViewById(2);
                Switch toggle = activity.findViewById(3);
                TextView summary = activity.findViewById(4);
                if (!input.getText().toString().equals("Ada") || !toggle.isChecked()) throw new AssertionError("Initial binding");
                input.setText("Eidos 🦀");
                toggle.setChecked(false);
                if (!summary.getText().toString().equals("Name: Eidos 🦀; notifications: false")) throw new AssertionError("Reactive UTF-8 binding: " + summary.getText());
                if (input.getWidth() <= 0 || summary.getHeight() <= 0) throw new AssertionError("Native layout");
                try {
                    java.lang.reflect.Field handle = activity.getClass().getDeclaredField("app");
                    handle.setAccessible(true);
                    for (String methodName : new String[]{"rect", "textBytes"}) {
                        java.lang.reflect.Method method = activity.getClass().getDeclaredMethod(methodName, long.class, int.class);
                        method.setAccessible(true);
                        try {
                            method.invoke(activity, handle.getLong(activity), Integer.MAX_VALUE);
                            throw new AssertionError("Invalid node accepted by " + methodName);
                        } catch (java.lang.reflect.InvocationTargetException error) {
                            if (!(error.getCause() instanceof IllegalStateException)) throw new AssertionError(error);
                        }
                    }
                } catch (ReflectiveOperationException error) { throw new AssertionError(error); }

            });
            result.putString("stream", "Eidos bindings PASS: UTF-8 input, toggle, dirty text, native layout, JNI invalid-node errors");
            finish(Activity.RESULT_OK, result);
        } catch (Throwable error) {
            result.putString("stream", "Eidos bindings FAIL: " + error);
            finish(Activity.RESULT_CANCELED, result);
        }
    }
}
