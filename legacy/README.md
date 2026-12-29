# Archived USB2 receiver for firmware 1.4.0

**The current firmware types via USB3. It does not use this receiver.**

These files preserve the previous Python and Swift serial receiver and its offline tests. It expected the retired USB2 notes protocol. The previous Mac app and historical firmware images are excluded. The source is retained for reference and is outside the 1.5.0 build. The archived host scripts share the public checkout's board utilities. Run the synthetic tests from the repository root in the development environment.

```sh
python -B -m unittest discover -s legacy/tests -p 'test_notes*.py'
```

## 1.4.0용 Mac 수신기 소스

이전 USB2 직렬 수신기의 소스와 테스트입니다. 1.5.0에서는 보드가 USB3 키보드로 작동하므로 이 프로그램을 설치할 필요가 없습니다. 기존 앱 실행 파일과 과거 펌웨어 이미지는 배포하지 않습니다.
