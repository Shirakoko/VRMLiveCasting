param([Parameter(Mandatory)][int]$Port)
$ErrorActionPreference='Stop'
# A private, ephemeral certificate. This fixture never changes the Windows trust store.
$key=[Security.Cryptography.RSA]::Create(2048)
$req=[Security.Cryptography.X509Certificates.CertificateRequest]::new('CN=localhost',$key,
    [Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.RSASignaturePadding]::Pkcs1)
$names=[Security.Cryptography.X509Certificates.SubjectAlternativeNameBuilder]::new()
$names.AddDnsName('localhost')
$req.CertificateExtensions.Add($names.Build())
$cert=$req.CreateSelfSigned([datetimeoffset]::UtcNow.AddMinutes(-1),[datetimeoffset]::UtcNow.AddHours(1))
$listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,$Port)
try {
    $listener.Start()
    $client=$listener.AcceptTcpClient()
    try {
        $tls=[Net.Security.SslStream]::new($client.GetStream(),$false)
        try {
            $client.ReceiveTimeout=5000
            try {
                $tls.AuthenticateAsServer($cert)
                if ($tls.ReadByte() -lt 0) { 'rejected' } else { throw 'Untrusted certificate received application data' }
            } catch [Security.Authentication.AuthenticationException],[IO.IOException] {
                'rejected'
            }
        } finally { $tls.Dispose() }
    } finally { $client.Dispose() }
} finally { $listener.Stop(); $cert.Dispose(); $key.Dispose() }
