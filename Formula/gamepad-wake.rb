class GamepadWake < Formula
  desc "Switches on USB gamepad dongles that macOS leaves unconfigured"
  homepage "https://github.com/PushpenderIndia/homebrew-gamepad"
  url "https://github.com/PushpenderIndia/homebrew-gamepad/archive/refs/tags/v1.0.0.tar.gz"
  sha256 "666690aec2f98ed83bc773f4cb7b3566d18b9f422608fa2d9640e27c499ed9fa"
  license "MIT"

  depends_on :macos

  def install
    system "make", "install", "PREFIX=#{prefix}"
  end

  service do
    run opt_bin/"gamepad-wake"
    keep_alive true
    log_path var/"log/gamepad-wake.log"
    error_log_path var/"log/gamepad-wake.log"
  end

  test do
    assert_match version.to_s, shell_output("#{bin}/gamepad-wake --version")
  end
end
