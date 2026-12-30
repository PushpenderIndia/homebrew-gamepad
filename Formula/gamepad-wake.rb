class GamepadWake < Formula
  desc "Switches on USB gamepad dongles that macOS leaves unconfigured"
  homepage "https://github.com/PushpenderIndia/homebrew-gamepad"
  url "https://github.com/PushpenderIndia/homebrew-gamepad/archive/refs/tags/v1.0.1.tar.gz"
  sha256 "eb9496c98a17d10fe434bf131437039a39526873a08af493482f99328fe019b5"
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
