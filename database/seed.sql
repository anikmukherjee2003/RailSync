INSERT INTO datasets VALUES('demo');
INSERT INTO stations VALUES ('HWH','Howrah'),('BWN','Barddhaman'),('DGR','Durgapur'),
 ('ASN','Asansol'),('DHN','Dhanbad'),('GAYA','Gaya');
INSERT INTO trains VALUES ('RS101','Damodar Express'),('RS202','Bengal Intercity'),
 ('RS303','Coalfield Local');
INSERT INTO stops VALUES
 ('RS101',0,'HWH',360,360),('RS101',1,'BWN',422,425),('RS101',2,'DGR',475,477),
 ('RS101',3,'ASN',518,521),('RS101',4,'DHN',591,591),
 ('RS202',0,'HWH',810,810),('RS202',1,'BWN',878,882),('RS202',2,'ASN',962,965),
 ('RS202',3,'DHN',1030,1035),('RS202',4,'GAYA',1180,1180),
 ('RS303',0,'HWH',500,500),('RS303',1,'BWN',572,575),('RS303',2,'DGR',633,635),
 ('RS303',3,'ASN',687,690),('RS303',4,'DHN',780,780);
INSERT INTO journeys VALUES (1,'RS101','2030-01-15'),(2,'RS202','2030-01-15'),
 (3,'RS303','2030-01-15'),(4,'RS101','2030-01-16');
INSERT INTO coaches VALUES (1,'C1','CC',9500),(1,'S1','SL',3800),(2,'S1','SL',4000),
 (2,'S2','SL',4000),(3,'D1','SL',3200),(4,'S1','SL',3800);
WITH RECURSIVE nums(n) AS (VALUES(1) UNION ALL SELECT n+1 FROM nums WHERE n<72)
INSERT INTO seats(journey,coach,number)
 SELECT journey,code,n FROM coaches CROSS JOIN nums
 WHERE n<=CASE WHEN journey=1 AND code='C1' THEN 1 WHEN journey=1 THEN 4 ELSE 72 END
 ORDER BY journey,code,n;
