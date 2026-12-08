stop();

// --- 全局日志更新函数 ---
_global.UpdateLogText = function(newText:String):Void {
    // 逻辑：如果传入空字符串，则执行清空并隐藏背景
    if (newText == "" || newText == null || newText == "CLEAN") {
        _root.Output_txt.text = "";
        _root.bg._visible = false; // 自动隐藏背景元件
    } else {
        _root.bg._visible = true;  // 只要有文字就显示背景
        _root.Output_txt.text += newText;
        // 自动滚动到最底层
        _root.Output_txt.scroll = _root.Output_txt.maxscroll;
    }
};

// --- 测试追加函数 ---
_global.TestAppendLog = function(msg:String):Void {
    _root.bg._visible = true;
    _root.Output_txt.text += msg + "\n";
    _root.Output_txt.scroll = _root.Output_txt.maxscroll;
};

// --- 初始化设置 ---
_root.Output_txt.text = "1234567";     // 初始文字设为空
_root.Output_txt.wordWrap = true;
_root.bg._visible = false;      // 初始状态隐藏背景

// --- 键盘测试监听 (保留你的调试习惯) ---
var keyListener:Object = new Object();
keyListener.onKeyDown = function() {
    // 按数字 1: 测试追加日志
    if (Key.getCode() == 49 || Key.getCode() == 97) {
        _global.TestAppendLog("[LOCAL TEST] Time: " + getTimer() + " ms");
    }
    // 按数字 2: 测试清空日志和背景
    if (Key.getCode() == 50 || Key.getCode() == 98) {
        _global.UpdateLogText("");
    }
};
Key.addListener(keyListener);
