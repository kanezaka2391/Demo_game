stop();

var buttonConfigs = [
    {name: "TestButton1", label: "Console"},
    {name: "TestButton2", label: "Nothing"}
];

_root._btnData = {};
for (var i = 0; i < buttonConfigs.length; i++) {
    var cfg = buttonConfigs[i];
    var btn = _root[cfg.name];
    if (btn) {
        btn.stop();
        if (btn.label) {
            btn.label.text = cfg.label;
        }
        _root._btnData[cfg.name] = {
            x: btn._x, y: btn._y,
            w: btn._width, h: btn._height
        };
    }
}

function SetRayCursorPos(u:Number, v:Number, bTrigger:Boolean):Void
{
    if (u < 0 || v < 0) {
        _root.RayTagMc._visible = false;
        for (var name in _root._btnData) {
            _root[name]._xscale = 100;
            _root[name]._yscale = 100;
        }
        _root._hoveredBtn = null;
        return;
    }

    _root.RayTagMc._visible = true;
    _root.RayTagMc._x = u * Stage.width;
    _root.RayTagMc._y = v * Stage.height;

    _root._hoveredBtn = null;
    for (var name in _root._btnData) {
        var d = _root._btnData[name];
        var btn = _root[name];
        var hw = d.w * 0.5;
        var hh = d.h * 0.5;
        var dx = _root.RayTagMc._x - d.x;
        var dy = _root.RayTagMc._y - d.y;
        var isHover = (dx >= -hw && dx <= hw && dy >= -hh && dy <= hh);

        btn._xscale = isHover ? 110 : 100;
        btn._yscale = isHover ? 110 : 100;
        if (isHover) _root._hoveredBtn = name;
    }

    if (bTrigger && _root._hoveredBtn != null) {
        fscommand("ButtonPressed", _root._hoveredBtn);
    }
}