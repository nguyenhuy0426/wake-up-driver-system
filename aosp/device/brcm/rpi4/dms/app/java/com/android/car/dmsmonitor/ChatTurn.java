// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/ChatTurn.java
package com.android.car.dmsmonitor;

/** Một lượt hội thoại. Bất biến trừ phần text của câu trả lời đang chảy về. */
final class ChatTurn {

    static final String ROLE_USER = "user";
    static final String ROLE_ASSISTANT = "assistant";

    final String role;
    private final StringBuilder mText = new StringBuilder();

    ChatTurn(String role, String text) {
        this.role = role;
        if (text != null) mText.append(text);
    }

    String text() {
        return mText.toString();
    }

    void append(String chunk) {
        if (chunk != null) mText.append(chunk);
    }

    boolean isUser() {
        return ROLE_USER.equals(role);
    }

    boolean isEmpty() {
        return mText.length() == 0;
    }
}
