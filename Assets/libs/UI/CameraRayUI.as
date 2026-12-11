package {
	import flash.display.DisplayObject;
	import flash.display.MovieClip;
	import flash.system.fscommand;

	/**
	 * AS3 document class for CameraRayUI.fla.
	 * The three controls are placed on the stage and exported for ActionScript.
	 */
	public class CameraRayUI extends MovieClip {
		private var rayTag: DisplayObject;
		private var buttons: Array = [];
		private var hoveredButtonName: String = null;

		public function CameraRayUI() {
			stop();
			if (stage)
				initialize();
			else
				addEventListener("addedToStage", onAddedToStage, false, 0, true);
		}

		private function onAddedToStage(event: Object): void {
			removeEventListener("addedToStage", onAddedToStage);
			initialize();
		}

		private function initialize(): void {
			rayTag = getChildByName("RayTagMc");
			if (rayTag)
				rayTag.visible = false;

			addButton("TestButton1", "Console");
			addButton("TestButton2", "Nothing");
		}

		private function addButton(instanceName: String, labelText: String): void {
			var button: MovieClip = getChildByName(instanceName) as MovieClip;
			if (!button)
				return;

			button.stop();
			if (button.getChildByName("label")) {
				var label: Object = button.getChildByName("label");
				if ("text" in label)
				label.text = labelText;
			}

			buttons.push({
				name: instanceName,
				button: button,
				x: button.x,
				y: button.y,
				width: button.width,
				height: button.height
			});
		}

		/** Called by CRYENGINE with normalized stage coordinates. */
		public function SetRayCursorPos(u: Number, v: Number, triggerJustPressed: Boolean = false): void {
			if (!stage || !rayTag)
				return;

			if (u < 0 || v < 0) {
				rayTag.visible = false;
				resetButtonScales();
				hoveredButtonName = null;
				return;
			}

			rayTag.visible = true;
			rayTag.x = u * stage.stageWidth;
			rayTag.y = v * stage.stageHeight;

			hoveredButtonName = null;
			for each(var data: Object in buttons) {
				var halfWidth: Number = data.width * 0.5;
				var halfHeight: Number = data.height * 0.5;
				var dx: Number = rayTag.x - data.x;
				var dy: Number = rayTag.y - data.y;
				var isHover: Boolean = dx >= -halfWidth && dx <= halfWidth && dy >= -halfHeight && dy <= halfHeight;

				data.button.scaleX = isHover ? 1.1 : 1.0;
				data.button.scaleY = isHover ? 1.1 : 1.0;
				if (isHover)
					hoveredButtonName = data.name;
			}

			if (triggerJustPressed && hoveredButtonName != null)
				fscommand("ButtonPressed", hoveredButtonName);
		}

		private function resetButtonScales(): void {
			for each(var data: Object in buttons) {
				data.button.scaleX = 1.0;
				data.button.scaleY = 1.0;
			}
		}
	}
}
